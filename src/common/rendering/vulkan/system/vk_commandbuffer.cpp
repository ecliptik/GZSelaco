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

#include "vk_commandbuffer.h"
#include "vk_renderdevice.h"
#include "zvulkan/vulkanswapchain.h"
#include "zvulkan/vulkanbuilders.h"
#include "vulkan/textures/vk_framebuffer.h"
#include "vulkan/renderer/vk_renderstate.h"
#include "vulkan/renderer/vk_postprocess.h"
#include "hw_clock.h"
#include "v_video.h"

extern int rendered_commandbuffers;
int current_rendered_commandbuffers;

extern bool gpuStatActive;
extern bool keepGpuStatActive;
extern FString gpuStatOutput;

VkCommandBufferManager::VkCommandBufferManager(VulkanRenderDevice* fb, VkQueue *queue, int queueFamily, bool uploadOnly) : fb(fb)
{
	mIsUploadOnly = uploadOnly;
	fbQueue = queue;

	mCommandPool = CommandPoolBuilder()
		.QueueFamily(queueFamily)
		.DebugName("mCommandPool")
		.Create(fb->device.get());

	CreateSlotObjects(0);
}

VkCommandBufferManager::~VkCommandBufferManager()
{
}

void VkCommandBufferManager::CreateSlotObjects(int index)
{
	FrameSlot& slot = mSlots[index];
	if (slot.SubmitFence[0])
		return;

	for (auto& semaphore : slot.SubmitSemaphore)
		semaphore.reset(new VulkanSemaphore(fb->device.get()));

	for (auto& fence : slot.SubmitFence)
		fence.reset(new VulkanFence(fb->device.get()));

	for (int i = 0; i < maxConcurrentSubmitCount; i++)
		slot.SubmitWaitFences[i] = slot.SubmitFence[i]->fence;

	if (!mIsUploadOnly && fb->device->GraphicsTimeQueries)
	{
		slot.TimestampQueryPool = QueryPoolBuilder()
			.QueryType(VK_QUERY_TYPE_TIMESTAMP, MaxTimestampQueries)
			.Create(fb->device.get());

		GetDrawCommands()->resetQueryPool(slot.TimestampQueryPool.get(), 0, MaxTimestampQueries);
	}
}

void VkCommandBufferManager::SetFramesInFlight(int count)
{
	count = clamp(count, 1, (int)MaxFramesInFlight);
	if (mIsUploadOnly || count == mFramesInFlight)
		return;

	WaitForFramesInFlight();

	for (int i = 0; i < count; i++)
		CreateSlotObjects(i);

	if (count > 1 && !mFrameChainSemaphores[0])
	{
		for (auto& semaphore : mFrameChainSemaphores)
			semaphore.reset(new VulkanSemaphore(fb->device.get()));
	}

	// The current slot stays: it may hold submits from the gap since the last present.
	// Dropping to one frame simply keeps using it.
	mFramesInFlight = count;
	if (mCurrentSlot >= count && mSlots[mCurrentSlot].NextSubmit == 0)
		mCurrentSlot = 0;
}

void VkCommandBufferManager::WaitForFramesInFlight()
{
	// Oldest frame first, which is the current slot's: delete lists must be freed in the
	// order they were filled (a descriptor pool can be retired after sets allocated from it).
	for (int i = 0; i < MaxFramesInFlight; i++)
	{
		int index = (mCurrentSlot + i) % MaxFramesInFlight;
		if (mSlots[index].PendingWait)
			WaitForSlot(index, false);
	}
}

VulkanCommandBuffer* VkCommandBufferManager::GetTransferCommands()
{
	if (!mTransferCommands)
	{
		mTransferCommands = mCommandPool->createBuffer();
		mTransferCommands->SetDebugName("VulkanRenderDevice.mTransferCommands");
		mTransferCommands->begin();
	}
	return mTransferCommands.get();
}

VulkanCommandBuffer* VkCommandBufferManager::GetDrawCommands()
{
	if (!mDrawCommands && !mIsUploadOnly)
	{
		mDrawCommands = mCommandPool->createBuffer();
		mDrawCommands->SetDebugName("VulkanRenderDevice.mDrawCommands");
		mDrawCommands->begin();
	}
	return mDrawCommands.get();
}

std::unique_ptr<VulkanCommandBuffer> VkCommandBufferManager::CreateUnmanagedCommands() {
	std::unique_ptr<VulkanCommandBuffer> cmds = mCommandPool->createBuffer();
	cmds->SetDebugName("VulkanFrameBuffer.arbitraryCommands");
	cmds->begin();

	return cmds;
}

void VkCommandBufferManager::BeginFrame()
{
	FrameSlot& slot = mSlots[mCurrentSlot];
	if (slot.NextTimestampQuery > 0)
	{
		GetDrawCommands()->resetQueryPool(slot.TimestampQueryPool.get(), 0, slot.NextTimestampQuery);
		slot.NextTimestampQuery = 0;
	}
}

void VkCommandBufferManager::FlushCommands(VulkanCommandBuffer** commands, size_t count, VkQueue *queue, bool finish, bool lastsubmit)
{
	FinishPendingFrame();

	FrameSlot& slot = mSlots[mCurrentSlot];
	int currentIndex = slot.NextSubmit % maxConcurrentSubmitCount;

	if (slot.NextSubmit >= maxConcurrentSubmitCount)
	{
		vkWaitForFences(fb->device->device, 1, &slot.SubmitFence[currentIndex]->fence, VK_TRUE, std::numeric_limits<uint64_t>::max());
		vkResetFences(fb->device->device, 1, &slot.SubmitFence[currentIndex]->fence);
	}

	QueueSubmit submit;

	for (size_t i = 0; i < count; i++)
		submit.AddCommandBuffer(commands[i]);

	if (slot.NextSubmit > 0)
		submit.AddWait(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, slot.SubmitSemaphore[(slot.NextSubmit - 1) % maxConcurrentSubmitCount].get());

	// Never set with one frame in flight.
	if (mPendingFrameChain)
	{
		submit.AddWait(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, mPendingFrameChain);
		mPendingFrameChain = nullptr;
	}

	if (finish && fb->GetFramebufferManager()->PresentImageIndex != -1)
	{
		submit.AddWait(VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, fb->GetFramebufferManager()->GetImageAvailableSemaphore());
		submit.AddSignal(fb->GetFramebufferManager()->GetRenderFinishedSemaphore());
	}

	if (!lastsubmit)
		submit.AddSignal(slot.SubmitSemaphore[currentIndex].get());

	VulkanSemaphore* frameChain = nullptr;
	if (finish && mFramesInFlight > 1)
	{
		frameChain = mFrameChainSemaphores[mNextFrameChainSemaphore].get();
		mNextFrameChainSemaphore = (mNextFrameChainSemaphore + 1) % 2;
		submit.AddSignal(frameChain);
	}

	submit.Execute(fb->device.get(), *queue, slot.SubmitFence[currentIndex].get());
	slot.NextSubmit++;

	if (frameChain)
		mPendingFrameChain = frameChain;
}

void VkCommandBufferManager::FlushCommands(bool finish, bool lastsubmit, bool uploadOnly)
{
	if (!uploadOnly)
		fb->GetRenderState()->EndRenderPass();

	if ((!uploadOnly && mDrawCommands) || mTransferCommands)
	{
		VulkanCommandBuffer* commands[2];
		size_t count = 0;

		if (mTransferCommands)
		{
			mTransferCommands->end();
			commands[count++] = mTransferCommands.get();
			TransferDeleteList->Add(std::move(mTransferCommands));
		}

		if (!uploadOnly && mDrawCommands)
		{
			mDrawCommands->end();
			commands[count++] = mDrawCommands.get();
			DrawDeleteList->Add(std::move(mDrawCommands));
		}

		FlushCommands(commands, count, fbQueue, finish, lastsubmit);

		current_rendered_commandbuffers += (int)count;
	}
}

extern glcycle_t GPUWait, FPSWait;

// Wait for the GPU at the start of the next frame instead of right after the present,
// so the game logic between frames overlaps the GPU. On by default only where tested.
#ifdef __APPLE__
CVAR(Bool, vk_deferframewait, true, CVAR_ARCHIVE | CVAR_GLOBALCONFIG)
#else
CVAR(Bool, vk_deferframewait, false, CVAR_ARCHIVE | CVAR_GLOBALCONFIG)
#endif

// How many frames the CPU may get ahead of the GPU. With 2 the CPU records the next frame
// while the GPU still renders the last one, at the cost of a frame of input latency.
// 1 waits for each frame before starting the next (see vk_deferframewait for when).
// The per-frame buffers for 2 are only allocated if it is set when the renderer starts.
// 2 by default on macOS, where it gave about 9% more fps on an M1 Max at native resolution.
#ifdef __APPLE__
#define VK_FRAMESINFLIGHT_DEFAULT 2
#else
#define VK_FRAMESINFLIGHT_DEFAULT 1
#endif
CUSTOM_CVAR(Int, vk_framesinflight, VK_FRAMESINFLIGHT_DEFAULT, CVAR_ARCHIVE | CVAR_GLOBALCONFIG)
{
	if (self < 1) self = 1;
	else if (self > VkCommandBufferManager::MaxFramesInFlight) self = VkCommandBufferManager::MaxFramesInFlight;
}

void VkCommandBufferManager::WaitForCommands(bool finish, bool uploadOnly)
{
	FinishPendingFrame();

	// Callers of WaitForCommands(false) expect the GPU to be idle afterwards, so with more
	// than one frame in flight the other presented frames must finish too.
	if (!finish)
		WaitForFramesInFlight();

	if (finish)
	{
		Finish.Reset();
		Finish.Clock();

		fb->GetFramebufferManager()->AcquireImage();

	}

	FlushCommands(finish, true, uploadOnly);

	if (finish)
	{
		if (!fb->GetVSync()) {
			FPSWait.Reset();
			FPSWait.Clock();
			fb->FPSLimit();
			FPSWait.Unclock();
		}
		fb->GetFramebufferManager()->QueuePresent();

		if ((vk_deferframewait || mFramesInFlight > 1) && !uploadOnly && !mIsUploadOnly)
		{
			FrameSlot& slot = mSlots[mCurrentSlot];
			slot.PendingWait = true;
			slot.PendingTransferDeleteList = std::move(TransferDeleteList);
			slot.PendingDrawDeleteList = std::move(DrawDeleteList);
			TransferDeleteList = std::make_unique<DeleteList>();
			DrawDeleteList = std::make_unique<DeleteList>();

			// Record the next frame into the other slot. Its wait (for the frame before this
			// one) is left until its first submit or the start of the next frame.
			if (mFramesInFlight > 1)
				mCurrentSlot = (mCurrentSlot + 1) % mFramesInFlight;

			Finish.Unclock();
			rendered_commandbuffers = current_rendered_commandbuffers;
			current_rendered_commandbuffers = 0;
			return;
		}
	}

	FrameSlot& slot = mSlots[mCurrentSlot];
	int numWaitFences = min(slot.NextSubmit, (int)maxConcurrentSubmitCount);

	if (numWaitFences > 0)
	{
		if (finish) {
			GPUWait.Reset();
			GPUWait.Clock();
		}
		auto res = vkWaitForFences(fb->device->device, numWaitFences, slot.SubmitWaitFences, VK_TRUE, std::numeric_limits<uint64_t>::max());
		vkResetFences(fb->device->device, numWaitFences, slot.SubmitWaitFences);

		if (finish) {
			GPUWait.Unclock();
		}
	}

	DeleteFrameObjects(uploadOnly);
	slot.NextSubmit = 0;

	if (finish)
	{
		Finish.Unclock();
		rendered_commandbuffers = current_rendered_commandbuffers;
		current_rendered_commandbuffers = 0;
	}
}

void VkCommandBufferManager::FinishPendingFrame()
{
	if (mSlots[mCurrentSlot].PendingWait)
		WaitForSlot(mCurrentSlot, true);
}

void VkCommandBufferManager::WaitForSlot(int index, bool timeWait)
{
	FrameSlot& slot = mSlots[index];
	slot.PendingWait = false;

	int numWaitFences = min(slot.NextSubmit, (int)maxConcurrentSubmitCount);
	if (numWaitFences > 0)
	{
		if (timeWait)
		{
			GPUWait.Reset();
			GPUWait.Clock();
		}
		vkWaitForFences(fb->device->device, numWaitFences, slot.SubmitWaitFences, VK_TRUE, std::numeric_limits<uint64_t>::max());
		vkResetFences(fb->device->device, numWaitFences, slot.SubmitWaitFences);
		if (timeWait)
			GPUWait.Unclock();
	}

	slot.PendingTransferDeleteList.reset();
	slot.PendingDrawDeleteList.reset();
	slot.NextSubmit = 0;

	if (timeWait)
	{
		UpdateGpuStats(index);
	}
	else
	{
		// An extra wait for another frame in flight (a drain): drop its timings rather than
		// replace the stat output and toggle gpuStatActive a second time this frame.
		slot.TimeElapsedQueries.clear();
		slot.GroupStack.clear();
	}
}

void VkCommandBufferManager::DeleteFrameObjects(bool uploadOnly)
{
	// Also free a deferred frame's lists (shutdown calls this after vkDeviceWaitIdle,
	// while the descriptor pools their sets came from still exist).
	for (int i = 0; i < MaxFramesInFlight; i++)
	{
		FrameSlot& slot = mSlots[(mCurrentSlot + i) % MaxFramesInFlight]; // oldest first
		slot.PendingTransferDeleteList.reset();
		if (!uploadOnly)
			slot.PendingDrawDeleteList.reset();
	}

	TransferDeleteList = std::make_unique<DeleteList>();
	if (!uploadOnly)
		DrawDeleteList = std::make_unique<DeleteList>();
}

void VkCommandBufferManager::PushGroup(const FString& name)
{
	if (!gpuStatActive)
		return;

	FrameSlot& slot = mSlots[mCurrentSlot];
	if (slot.NextTimestampQuery < MaxTimestampQueries && fb->device->GraphicsTimeQueries)
	{
		TimestampQuery q;
		q.name = name;
		q.startIndex = slot.NextTimestampQuery++;
		q.endIndex = 0;
		GetDrawCommands()->writeTimestamp(VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, slot.TimestampQueryPool.get(), q.startIndex);
		slot.GroupStack.push_back(slot.TimeElapsedQueries.size());
		slot.TimeElapsedQueries.push_back(q);
	}
}

void VkCommandBufferManager::PopGroup()
{
	FrameSlot& slot = mSlots[mCurrentSlot];
	if (!gpuStatActive || slot.GroupStack.empty())
		return;

	TimestampQuery& q = slot.TimeElapsedQueries[slot.GroupStack.back()];
	slot.GroupStack.pop_back();

	if (slot.NextTimestampQuery < MaxTimestampQueries && fb->device->GraphicsTimeQueries)
	{
		q.endIndex = slot.NextTimestampQuery++;
		GetDrawCommands()->writeTimestamp(VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, slot.TimestampQueryPool.get(), q.endIndex);
	}
}

void VkCommandBufferManager::UpdateGpuStats(int index)
{
	FrameSlot& slot = mSlots[index];
	uint64_t timestamps[MaxTimestampQueries];
	if (slot.NextTimestampQuery > 0)
		slot.TimestampQueryPool->getResults(0, slot.NextTimestampQuery, sizeof(uint64_t) * slot.NextTimestampQuery, timestamps, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);

	double timestampPeriod = fb->device->PhysicalDevice.Properties.Properties.limits.timestampPeriod;

	gpuStatOutput = "";
	for (auto& q : slot.TimeElapsedQueries)
	{
		if (q.endIndex <= q.startIndex)
			continue;

		int64_t timeElapsed = max(static_cast<int64_t>(timestamps[q.endIndex] - timestamps[q.startIndex]), (int64_t)0);
		double timeNS = timeElapsed * timestampPeriod;

		FString out;
		out.Format("%s=%04.2f ms\n", q.name.GetChars(), timeNS / 1000000.0f);
		gpuStatOutput += out;
	}
	slot.TimeElapsedQueries.clear();
	slot.GroupStack.clear();

	gpuStatActive = keepGpuStatActive;
	keepGpuStatActive = false;
}
