/*
**  Vulkan backend
**  Copyright (c) 2016-2020 Magnus Norddahl
**
**  This software is provided 'as-is', without any express or implied
**  warranty.  In no event will the authors be held liable for any damages
**  arising from the use of this software.
**
**  Permission is granted to anyone to use this software for any purpose,
**  including commercial applications, and to alter it and redistribute it
**  freely, subject to the following restrictions:
**
**  1. The origin of this software must not be misrepresented; you must not
**     claim that you wrote the original software. If you use this software
**     in a product, an acknowledgment in the product documentation would be
**     appreciated but is not required.
**  2. Altered source versions must be plainly marked as such, and must not be
**     misrepresented as being the original software.
**  3. This notice may not be removed or altered from any source distribution.
**
*/

#include "vk_renderpass.h"
#include "vk_renderstate.h"
#include "vk_descriptorset.h"
#include "vk_raytrace.h"
#include "vulkan/textures/vk_renderbuffers.h"
#include "vulkan/textures/vk_samplers.h"
#include "vulkan/shaders/vk_shader.h"
#include "vulkan/shaders/vk_ppshader.h"
#include <zvulkan/vulkanbuilders.h>
#include "vulkan/system/vk_renderdevice.h"
#include "vulkan/system/vk_hwbuffer.h"
#include "flatvertices.h"
#include "hw_viewpointuniforms.h"
#include "v_2ddrawer.h"
#include "i_specialpaths.h"
#include "cmdlib.h"
#include "c_cvars.h"
#include "c_dispatch.h"
#include "version.h"
#include "textures.h"
#include <chrono>
#include <thread>
#include <atomic>

// Create the pipelines recorded in earlier sessions when the renderer starts
// (and after a resize or MSAA change), so play doesn't stall to compile them.
CVAR(Bool, vk_pipeline_prewarm, true, CVAR_ARCHIVE | CVAR_GLOBALCONFIG)

VkRenderPassManager::VkRenderPassManager(VulkanRenderDevice* fb) : fb(fb)
{
	FString path = M_GetCachePath(true);
	CreatePath(path.GetChars());
	CacheFilename = path + "/pipelinecache.zdpc";
	KeysFilename = path + "/pipelinekeys.zdpk";

	PipelineCacheBuilder builder;
	builder.DebugName("PipelineCache");

	try
	{
		FileReader fr;
		if (fr.OpenFile(CacheFilename.GetChars()))
		{
			std::vector<uint8_t> data;
			data.resize(fr.GetLength());
			if (fr.Read(data.data(), data.size()) == (FileReader::Size)data.size())
			{
				builder.InitialData(data.data(), data.size());
			}
		}
	}
	catch (...)
	{
	}

	PipelineCache = builder.Create(fb->device.get());
}

VkRenderPassManager::~VkRenderPassManager()
{
	SaveCache();
}

// Also called when the app goes to the background on iOS, which may then end
// it without the renderer shutting down.
void VkRenderPassManager::SaveCache()
{
	SavePipelineKeys();
	try
	{
		auto data = PipelineCache->GetCacheData();
		std::unique_ptr<FileWriter> fw(FileWriter::Open(CacheFilename.GetChars()));
		if (fw)
			fw->Write(data.data(), data.size());
	}
	catch (...)
	{
	}
}

void VkRenderPassManager::RenderBuffersReset()
{
	RenderPassSetup.clear();
	PPRenderPassSetup.clear();
	PrewarmPending = true;
}

VkRenderPassSetup *VkRenderPassManager::GetRenderPass(const VkRenderPassKey &key)
{
	auto &item = RenderPassSetup[key];
	if (!item)
		item.reset(new VkRenderPassSetup(fb, key));
	return item.get();
}

int VkRenderPassManager::GetVertexFormat(int numBindingPoints, int numAttributes, size_t stride, const FVertexBufferAttribute *attrs)
{
	for (size_t i = 0; i < VertexFormats.size(); i++)
	{
		const auto &f = VertexFormats[i];
		if (f.Attrs.size() == (size_t)numAttributes && f.NumBindingPoints == numBindingPoints && f.Stride == stride)
		{
			bool matches = true;
			for (int j = 0; j < numAttributes; j++)
			{
				if (memcmp(&f.Attrs[j], &attrs[j], sizeof(FVertexBufferAttribute)) != 0)
				{
					matches = false;
					break;
				}
			}

			if (matches)
				return (int)i;
		}
	}

	VkVertexFormat fmt;
	fmt.NumBindingPoints = numBindingPoints;
	fmt.Stride = stride;
	fmt.UseVertexData = 0;
	for (int j = 0; j < numAttributes; j++)
	{
		if (attrs[j].location == VATTR_COLOR)
			fmt.UseVertexData |= 1;
		else if (attrs[j].location == VATTR_NORMAL)
			fmt.UseVertexData |= 2;
		fmt.Attrs.push_back(attrs[j]);
	}
	VertexFormats.push_back(fmt);
	return (int)VertexFormats.size() - 1;
}

VkVertexFormat *VkRenderPassManager::GetVertexFormat(int index)
{
	if (index < 0 || (size_t)index >= VertexFormats.size())
		return nullptr;
	return &VertexFormats[index];
}

/////////////////////////////////////////////////////////////////////////////
// Pipeline pre-creation

// The list holds shader and vertex format indices, so it is only good for the
// build and the shader set that wrote it.
uint64_t VkRenderPassManager::GetPipelineKeysSignature()
{
	uint64_t hash = 14695981039346656037ull; // FNV-1a
	auto add = [&](const void *data, size_t size)
	{
		for (size_t i = 0; i < size; i++)
			hash = (hash ^ ((const uint8_t*)data)[i]) * 1099511628211ull;
	};
	auto addstr = [&](const char *str) { add(str, strlen(str) + 1); };

	uint32_t sizes[] = { 1, (uint32_t)sizeof(VkRenderPassKey), (uint32_t)sizeof(VkPipelineKey), (uint32_t)sizeof(FVertexBufferAttribute) };
	add(sizes, sizeof(sizes));
	addstr(GetVersionString());
	addstr(GetGitHash());
	const auto &props = fb->device->PhysicalDevice.Properties.Properties;
	add(&props.vendorID, sizeof(props.vendorID));
	add(&props.deviceID, sizeof(props.deviceID));
	add(&props.driverVersion, sizeof(props.driverVersion));
	for (const auto &shader : usershaders)
	{
		addstr(shader.shader.GetChars());
		addstr(shader.defines.GetChars());
		int type = (int)shader.shaderType;
		add(&type, sizeof(type));
	}
	return hash;
}

void VkRenderPassManager::LoadPipelineKeys()
{
	PipelineKeysSignature = GetPipelineKeysSignature();
	PipelineKeysLoaded = true;

	try
	{
		FileReader fr;
		if (!fr.OpenFile(KeysFilename.GetChars()))
			return;

		char magic[4];
		uint64_t signature;
		uint32_t numFormats, numPipelines;
		if (fr.Read(magic, 4) != 4 || memcmp(magic, "ZDPK", 4) != 0 ||
			fr.Read(&signature, 8) != 8 || signature != PipelineKeysSignature ||
			fr.Read(&numFormats, 4) != 4 || numFormats > 256)
			return;

		// File vertex format index -> this session's index
		std::vector<int> formatMap;
		for (uint32_t i = 0; i < numFormats; i++)
		{
			int32_t header[3]; // binding points, stride, attributes
			if (fr.Read(header, sizeof(header)) != sizeof(header) || header[0] < 0 || header[0] > VATTR_MAX || header[1] < 0 || header[2] < 0 || header[2] > VATTR_MAX)
				return;
			FVertexBufferAttribute attrs[VATTR_MAX];
			if (fr.Read(attrs, sizeof(FVertexBufferAttribute) * header[2]) != (FileReader::Size)(sizeof(FVertexBufferAttribute) * header[2]))
				return;
			bool valid = true;
			for (int j = 0; j < header[2]; j++)
				valid = valid && attrs[j].binding >= 0 && attrs[j].binding < header[0] && attrs[j].location >= 0 && attrs[j].location < VATTR_MAX &&
					attrs[j].format >= 0 && attrs[j].format <= VFmt_Byte4_UInt;
			formatMap.push_back(valid ? GetVertexFormat(header[0], header[2], header[1], attrs) : -1);
		}

		if (fr.Read(&numPipelines, 4) != 4 || numPipelines > MaxRecordedPipelines)
			return;
		for (uint32_t i = 0; i < numPipelines; i++)
		{
			RecordedPipeline entry;
			if (fr.Read(&entry, sizeof(entry)) != sizeof(entry))
				return;
			if (entry.Key.VertexFormat < 0 || (size_t)entry.Key.VertexFormat >= formatMap.size() || formatMap[entry.Key.VertexFormat] < 0)
				continue;
			entry.Key.VertexFormat = formatMap[entry.Key.VertexFormat];
			RecordedPipelines.insert(entry);
		}
	}
	catch (...)
	{
	}
}

void VkRenderPassManager::SavePipelineKeys()
{
	if (!RecordedPipelinesChanged || !PipelineKeysLoaded)
		return;
	RecordedPipelinesChanged = false;

	try
	{
		std::unique_ptr<FileWriter> fw(FileWriter::Open(KeysFilename.GetChars()));
		if (!fw)
			return;

		uint32_t numFormats = (uint32_t)VertexFormats.size();
		fw->Write("ZDPK", 4);
		fw->Write(&PipelineKeysSignature, 8);
		fw->Write(&numFormats, 4);
		for (const auto &fmt : VertexFormats)
		{
			int32_t header[3] = { fmt.NumBindingPoints, (int32_t)fmt.Stride, (int32_t)fmt.Attrs.size() };
			fw->Write(header, sizeof(header));
			fw->Write(fmt.Attrs.data(), sizeof(FVertexBufferAttribute) * fmt.Attrs.size());
		}
		uint32_t numPipelines = (uint32_t)RecordedPipelines.size();
		fw->Write(&numPipelines, 4);
		for (const auto &entry : RecordedPipelines)
			fw->Write(&entry, sizeof(entry));
	}
	catch (...)
	{
	}
}

void VkRenderPassManager::RecordPipeline(const VkRenderPassKey &passKey, const VkPipelineKey &key, double ms)
{
	LazyPipelines++;
	LazyPipelinesMs += ms;
	LazyPipelinesWorstMs = std::max(LazyPipelinesWorstMs, ms);

	// A pipeline made while the shaders are still compiling uses a stand-in shader: don't keep it
	if (!fb->GetShaderManager()->IsReady() || RecordedPipelines.size() >= MaxRecordedPipelines)
		return;

	RecordedPipeline entry;
	entry.PassKey = passKey;
	entry.Key = key;
	if (RecordedPipelines.insert(entry).second)
		RecordedPipelinesChanged = true;
}

// Called at the start of a frame. Creates the recorded pipelines after the
// render pass setups were (re)made: at startup and after a resize or MSAA change.
void VkRenderPassManager::PrewarmPipelines()
{
	if (!PrewarmPending || !fb->GetShaderManager()->IsReady())
		return;
	PrewarmPending = false;

	if (!PipelineKeysLoaded)
		LoadPipelineKeys();
	else
		SavePipelineKeys(); // keep the file current in case the game doesn't exit cleanly

	if (!vk_pipeline_prewarm || RecordedPipelines.empty())
		return;

	auto start = std::chrono::steady_clock::now();
	int sceneSamples = fb->GetBuffers()->GetSceneSamples();

	struct Job
	{
		VkRenderPassSetup *setup;
		VkPipelineKey key;
		std::unique_ptr<GraphicsPipelineBuilder> builder;
		std::unique_ptr<VulkanPipeline> pipeline;
	};
	std::vector<Job> jobs;
	int skipped = 0;
	for (const auto &entry : RecordedPipelines)
	{
		// Only the sample counts in use now: 1 for 2D and post-processing, or the scene's
		if (entry.PassKey.Samples != 1 && entry.PassKey.Samples != sceneSamples)
			continue;
		auto setup = GetRenderPass(entry.PassKey);
		if (setup->Pipelines.find(entry.Key) != setup->Pipelines.end())
			continue;
		auto builder = setup->PreparePipeline(entry.Key);
		if (!builder)
		{
			skipped++;
			continue;
		}
		jobs.push_back({ setup, entry.Key, std::move(builder), nullptr });
	}

	// Pipeline creation is thread safe (the pipeline cache synchronizes itself),
	// and the driver compiles shaders as it goes, so spread the work out.
	std::atomic<size_t> next(0);
	auto worker = [&]()
	{
		for (size_t i = next++; i < jobs.size(); i = next++)
		{
			try
			{
				jobs[i].pipeline = jobs[i].builder->Create(fb->device.get());
			}
			catch (...)
			{
			}
		}
	};
	int numThreads = (int)std::min<size_t>(std::max(1u, std::thread::hardware_concurrency() / 2), std::min<size_t>(jobs.size(), 8));
	std::vector<std::thread> threads;
	for (int i = 1; i < numThreads; i++)
		threads.emplace_back(worker);
	worker();
	for (auto &thread : threads)
		thread.join();

	int created = 0;
	for (auto &job : jobs)
	{
		if (job.pipeline)
		{
			job.setup->Pipelines[job.key] = std::move(job.pipeline);
			created++;
		}
		else
		{
			skipped++;
		}
	}

	double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	PrewarmedPipelines += created;
	PrewarmedPipelinesMs += ms;
	Printf("Vulkan: pre-created %d of %d recorded pipelines in %.1f ms (%d threads%s)\n", created, (int)RecordedPipelines.size(), ms, numThreads,
		skipped ? FStringf(", %d unusable", skipped).GetChars() : "");
}

void VkRenderPassManager::PrintPipelineStats()
{
	Printf("Vulkan pipelines: %d created at first use in %.1f ms (worst %.1f ms), %d pre-created in %.1f ms, %d recorded\n",
		LazyPipelines, LazyPipelinesMs, LazyPipelinesWorstMs, PrewarmedPipelines, PrewarmedPipelinesMs, (int)RecordedPipelines.size());
}

CCMD(vk_pipelinestats)
{
	if (auto vk = dynamic_cast<VulkanRenderDevice *>(screen))
		if (vk->GetRenderPassManager())
			vk->GetRenderPassManager()->PrintPipelineStats();
}

VulkanPipelineLayout* VkRenderPassManager::GetPipelineLayout(int numLayers)
{
	if (PipelineLayouts.size() <= (size_t)numLayers)
		PipelineLayouts.resize(numLayers + 1);

	auto &layout = PipelineLayouts[numLayers];
	if (layout)
		return layout.get();

	auto descriptors = fb->GetDescriptorSetManager();

	PipelineLayoutBuilder builder;
	builder.AddSetLayout(descriptors->GetFixedSetLayout());
	builder.AddSetLayout(descriptors->GetHWBufferSetLayout());
	if (numLayers != 0)
		builder.AddSetLayout(descriptors->GetTextureSetLayout(numLayers));
	builder.AddPushConstantRange(VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PushConstants));
	builder.DebugName("VkRenderPassManager.PipelineLayout");
	layout = builder.Create(fb->device.get());
	return layout.get();
}

VkPPRenderPassSetup* VkRenderPassManager::GetPPRenderPass(const VkPPRenderPassKey& key)
{
	auto& passSetup = PPRenderPassSetup[key];
	if (!passSetup)
		passSetup.reset(new VkPPRenderPassSetup(fb, key));
	return passSetup.get();
}

/////////////////////////////////////////////////////////////////////////////

VkRenderPassSetup::VkRenderPassSetup(VulkanRenderDevice* fb, const VkRenderPassKey &key) : PassKey(key), fb(fb)
{
}

std::unique_ptr<VulkanRenderPass> VkRenderPassSetup::CreateRenderPass(int clearTargets)
{
	auto buffers = fb->GetBuffers();

	VkFormat drawBufferFormats[] = { VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R8G8B8A8_UNORM, buffers->SceneNormalFormat };

	RenderPassBuilder builder;

	builder.AddAttachment(
		PassKey.DrawBufferFormat, (VkSampleCountFlagBits)PassKey.Samples,
		(clearTargets & CT_Color) ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE,
		VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

	for (int i = 1; i < PassKey.DrawBuffers; i++)
	{
		builder.AddAttachment(
			drawBufferFormats[i], (VkSampleCountFlagBits)PassKey.Samples,
			(clearTargets & CT_Color) ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE,
			VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
	}
	if (PassKey.DepthStencil)
	{
		builder.AddDepthStencilAttachment(
			buffers->SceneDepthStencilFormat, (VkSampleCountFlagBits)PassKey.Samples,
			(clearTargets & CT_Depth) ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE,
			(clearTargets & CT_Stencil) ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE,
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
	}
	builder.AddSubpass();
	for (int i = 0; i < PassKey.DrawBuffers; i++)
		builder.AddSubpassColorAttachmentRef(i, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
	if (PassKey.DepthStencil)
	{
		builder.AddSubpassDepthStencilAttachmentRef(PassKey.DrawBuffers, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
		builder.AddExternalSubpassDependency(
			VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT);
	}
	else
	{
		builder.AddExternalSubpassDependency(
			VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
			VK_ACCESS_COLOR_ATTACHMENT_READ_BIT);
	}
	builder.DebugName("VkRenderPassSetup.RenderPass");
	return builder.Create(fb->device.get());
}

VulkanRenderPass *VkRenderPassSetup::GetRenderPass(int clearTargets)
{
	if (!RenderPasses[clearTargets])
		RenderPasses[clearTargets] = CreateRenderPass(clearTargets);
	return RenderPasses[clearTargets].get();
}

VulkanPipeline *VkRenderPassSetup::GetPipeline(const VkPipelineKey &key)
{
	auto &item = Pipelines[key];
	if (!item)
	{
		auto start = std::chrono::steady_clock::now();
		auto builder = PreparePipeline(key);
		if (!builder)
			I_FatalError("No shader for pipeline (effect %d, special %d, alphatest %d)", (int)key.EffectState, (int)key.SpecialEffect, (int)key.AlphaTest);
		item = builder->Create(fb->device.get());
		double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		if (ms >= 5.0)
			Printf("Vulkan pipeline created in %.1f ms (effect %d, special %d, alphatest %d)\n", ms, (int)key.EffectState, (int)key.SpecialEffect, (int)key.AlphaTest);
		fb->GetRenderPassManager()->RecordPipeline(PassKey, key, ms);
	}
	return item.get();
}

std::unique_ptr<GraphicsPipelineBuilder> VkRenderPassSetup::PreparePipeline(const VkPipelineKey &key)
{
	auto manager = fb->GetRenderPassManager();

	// Keys read back from a file get the same checks as the tables below need
	if (key.DrawType < 0 || key.DrawType > 4 || key.DepthFunc < 0 || key.DepthFunc > 2 || key.StencilPassOp < 0 || key.StencilPassOp > 2 ||
		key.VertexFormat < 0 || !manager->GetVertexFormat(key.VertexFormat) || key.NumTextureLayers < 0 || key.NumTextureLayers > 64 ||
		key.SpecialEffect < EFF_NONE || key.SpecialEffect >= MAX_EFFECTS || key.EffectState < 0)
		return nullptr;

	VkShaderProgram *program;
	if (key.SpecialEffect != EFF_NONE)
	{
		program = fb->GetShaderManager()->GetEffect(key.SpecialEffect, PassKey.DrawBuffers > 1 ? GBUFFER_PASS : NORMAL_PASS);
	}
	else
	{
		program = fb->GetShaderManager()->Get(key.EffectState, key.AlphaTest, PassKey.DrawBuffers > 1 ? GBUFFER_PASS : NORMAL_PASS);
	}
	if (!program || !program->vert || !program->frag)
		return nullptr;

	auto pbuilder = std::make_unique<GraphicsPipelineBuilder>();
	GraphicsPipelineBuilder &builder = *pbuilder;
	builder.Cache(manager->GetCache());

	builder.AddVertexShader(program->vert.get());
	builder.AddFragmentShader(program->frag.get());

	const VkVertexFormat &vfmt = *manager->GetVertexFormat(key.VertexFormat);

	for (int i = 0; i < vfmt.NumBindingPoints; i++)
		builder.AddVertexBufferBinding(i, vfmt.Stride);

	const static VkFormat vkfmts[] = {
		VK_FORMAT_R32G32B32A32_SFLOAT,
		VK_FORMAT_R32G32B32_SFLOAT,
		VK_FORMAT_R32G32_SFLOAT,
		VK_FORMAT_R32_SFLOAT,
		VK_FORMAT_R8G8B8A8_UNORM,
		VK_FORMAT_A2B10G10R10_SNORM_PACK32,
		VK_FORMAT_R8G8B8A8_UINT
	};

	bool inputLocations[VATTR_MAX] = {};

	for (size_t i = 0; i < vfmt.Attrs.size(); i++)
	{
		const auto &attr = vfmt.Attrs[i];
		builder.AddVertexAttribute(attr.location, attr.binding, vkfmts[attr.format], attr.offset);
		inputLocations[attr.location] = true;
	}

	// Vulkan requires an attribute binding for each location specified in the shader
	for (int i = 0; i < VATTR_MAX; i++)
	{
		if (!inputLocations[i])
			builder.AddVertexAttribute(i, 0, i != 8 ? VK_FORMAT_R32G32B32_SFLOAT : VK_FORMAT_R8G8B8A8_UINT, 0);
	}

	builder.AddDynamicState(VK_DYNAMIC_STATE_VIEWPORT);
	builder.AddDynamicState(VK_DYNAMIC_STATE_SCISSOR);
	builder.AddDynamicState(VK_DYNAMIC_STATE_DEPTH_BIAS);
	builder.AddDynamicState(VK_DYNAMIC_STATE_STENCIL_REFERENCE);

	// Note: the actual values are ignored since we use dynamic viewport+scissor states
	builder.Viewport(0.0f, 0.0f, 320.0f, 200.0f);
	builder.Scissor(0, 0, 320, 200);

	static const VkPrimitiveTopology vktopology[] = {
		VK_PRIMITIVE_TOPOLOGY_POINT_LIST,
		VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
		VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
		VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN,
		VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP
	};

	static const VkStencilOp op2vk[] = { VK_STENCIL_OP_KEEP, VK_STENCIL_OP_INCREMENT_AND_CLAMP, VK_STENCIL_OP_DECREMENT_AND_CLAMP };
	static const VkCompareOp depthfunc2vk[] = { VK_COMPARE_OP_LESS, VK_COMPARE_OP_LESS_OR_EQUAL, VK_COMPARE_OP_ALWAYS };

	builder.Topology(vktopology[key.DrawType]);
	builder.DepthStencilEnable(key.DepthTest, key.DepthWrite, key.StencilTest);
	builder.DepthFunc(depthfunc2vk[key.DepthFunc]);
	if (fb->device->EnabledFeatures.Features.depthClamp)
		builder.DepthClampEnable(key.DepthClamp);
	builder.DepthBias(key.DepthBias, 0.0f, 0.0f, 0.0f);

	// Note: CCW and CW is intentionally swapped here because the vulkan and opengl coordinate systems differ.
	// main.vp addresses this by patching up gl_Position.z, which has the side effect of flipping the sign of the front face calculations.
	builder.Cull(key.CullMode == Cull_None ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT, key.CullMode == Cull_CW ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE);

	builder.Stencil(VK_STENCIL_OP_KEEP, op2vk[key.StencilPassOp], VK_STENCIL_OP_KEEP, VK_COMPARE_OP_EQUAL, 0xffffffff, 0xffffffff, 0);

	ColorBlendAttachmentBuilder blendbuilder;
	blendbuilder.ColorWriteMask((VkColorComponentFlags)key.ColorMask);
	BlendMode(blendbuilder, key.RenderStyle);

	for (int i = 0; i < PassKey.DrawBuffers; i++)
		builder.AddColorBlendAttachment(blendbuilder.Create());

	builder.RasterizationSamples((VkSampleCountFlagBits)PassKey.Samples);

	builder.Layout(manager->GetPipelineLayout(key.NumTextureLayers));
	builder.RenderPass(GetRenderPass(0));
	builder.DebugName("VkRenderPassSetup.Pipeline");

	return pbuilder;
}

/////////////////////////////////////////////////////////////////////////////

VkPPRenderPassSetup::VkPPRenderPassSetup(VulkanRenderDevice* fb, const VkPPRenderPassKey& key) : fb(fb)
{
	CreateDescriptorLayout(key);
	CreatePipelineLayout(key);
	CreateRenderPass(key);
	CreatePipeline(key);
}

void VkPPRenderPassSetup::CreateDescriptorLayout(const VkPPRenderPassKey& key)
{
	DescriptorSetLayoutBuilder builder;
	for (int i = 0; i < key.InputTextures; i++)
		builder.AddBinding(i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT);
	if (key.ShadowMapBuffers)
	{
		builder.AddBinding(LIGHTNODES_BINDINGPOINT, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT);
		builder.AddBinding(LIGHTLINES_BINDINGPOINT, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT);
		builder.AddBinding(LIGHTLIST_BINDINGPOINT, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT);
	}
	builder.DebugName("VkPPRenderPassSetup.DescriptorLayout");
	DescriptorLayout = builder.Create(fb->device.get());
}

void VkPPRenderPassSetup::CreatePipelineLayout(const VkPPRenderPassKey& key)
{
	PipelineLayoutBuilder builder;
	builder.AddSetLayout(DescriptorLayout.get());
	if (key.Uniforms > 0)
		builder.AddPushConstantRange(VK_SHADER_STAGE_FRAGMENT_BIT, 0, key.Uniforms);
	builder.DebugName("VkPPRenderPassSetup.PipelineLayout");
	PipelineLayout = builder.Create(fb->device.get());
}

void VkPPRenderPassSetup::CreatePipeline(const VkPPRenderPassKey& key)
{
	GraphicsPipelineBuilder builder;
	builder.Cache(fb->GetRenderPassManager()->GetCache());
	builder.AddVertexShader(key.Shader->VertexShader.get());
	builder.AddFragmentShader(key.Shader->FragmentShader.get());

	builder.AddVertexBufferBinding(0, sizeof(FFlatVertex));
	builder.AddVertexAttribute(0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(FFlatVertex, x));
	builder.AddVertexAttribute(1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(FFlatVertex, u));
	builder.AddDynamicState(VK_DYNAMIC_STATE_VIEWPORT);
	builder.AddDynamicState(VK_DYNAMIC_STATE_SCISSOR);
	// Note: the actual values are ignored since we use dynamic viewport+scissor states
	builder.Viewport(0.0f, 0.0f, 320.0f, 200.0f);
	builder.Scissor(0, 0, 320, 200);
	if (key.StencilTest != WhichDepthStencil::None)
	{
		builder.AddDynamicState(VK_DYNAMIC_STATE_STENCIL_REFERENCE);
		builder.DepthStencilEnable(false, false, true);
		builder.Stencil(VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_COMPARE_OP_EQUAL, 0xffffffff, 0xffffffff, 0);
	}
	builder.Topology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP);

	ColorBlendAttachmentBuilder blendbuilder;
	BlendMode(blendbuilder, key.BlendMode);
	builder.AddColorBlendAttachment(blendbuilder.Create());

	builder.RasterizationSamples(key.Samples);
	builder.Layout(PipelineLayout.get());
	builder.RenderPass(RenderPass.get());
	builder.DebugName("VkPPRenderPassSetup.Pipeline");
	Pipeline = builder.Create(fb->device.get());
}

void VkPPRenderPassSetup::CreateRenderPass(const VkPPRenderPassKey& key)
{
	RenderPassBuilder builder;
	if (key.SwapChain)
		builder.AddAttachment(key.OutputFormat, key.Samples, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
	else
		builder.AddAttachment(key.OutputFormat, key.Samples, VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
	if (key.StencilTest == WhichDepthStencil::Scene)
	{
		builder.AddDepthStencilAttachment(
			fb->GetBuffers()->SceneDepthStencilFormat, key.Samples,
			VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE,
			VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE,
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
	}
	if (key.StencilTest == WhichDepthStencil::Pipeline)
	{
		builder.AddDepthStencilAttachment(
			fb->GetBuffers()->PipelineDepthStencilFormat, key.Samples,
			VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE,
			VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE,
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
	}

	builder.AddSubpass();
	builder.AddSubpassColorAttachmentRef(0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
	if (key.StencilTest != WhichDepthStencil::None)
	{
		builder.AddSubpassDepthStencilAttachmentRef(1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
		builder.AddExternalSubpassDependency(
			VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_SHADER_READ_BIT);
	}
	else
	{
		builder.AddExternalSubpassDependency(
			VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
			VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
			VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_SHADER_READ_BIT);
	}

	builder.DebugName("VkPPRenderPassSetup.RenderPass");
	RenderPass = builder.Create(fb->device.get());
}

/////////////////////////////////////////////////////////////////////////////

ColorBlendAttachmentBuilder& BlendMode(ColorBlendAttachmentBuilder& builder, const FRenderStyle& style)
{
	// Just in case Vulkan doesn't do this optimization itself
	if (style.BlendOp == STYLEOP_Add && style.SrcAlpha == STYLEALPHA_One && style.DestAlpha == STYLEALPHA_Zero && style.Flags == 0)
	{
		return builder;
	}

	static const int blendstyles[] = {
		VK_BLEND_FACTOR_ZERO,
		VK_BLEND_FACTOR_ONE,
		VK_BLEND_FACTOR_SRC_ALPHA,
		VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
		VK_BLEND_FACTOR_SRC_COLOR,
		VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
		VK_BLEND_FACTOR_DST_COLOR,
		VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR,
		VK_BLEND_FACTOR_DST_ALPHA,
		VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA,
	};

	static const int renderops[] = {
		0, VK_BLEND_OP_ADD, VK_BLEND_OP_SUBTRACT, VK_BLEND_OP_REVERSE_SUBTRACT, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1
	};

	int srcblend = blendstyles[style.SrcAlpha % STYLEALPHA_MAX];
	int dstblend = blendstyles[style.DestAlpha % STYLEALPHA_MAX];
	int blendequation = renderops[style.BlendOp & 15];

	if (blendequation == -1)	// This was a fuzz style.
	{
		srcblend = VK_BLEND_FACTOR_DST_COLOR;
		dstblend = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		blendequation = VK_BLEND_OP_ADD;
	}

	return builder.BlendMode((VkBlendOp)blendequation, (VkBlendFactor)srcblend, (VkBlendFactor)dstblend);
}
