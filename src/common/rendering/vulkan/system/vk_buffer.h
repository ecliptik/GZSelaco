
#pragma once

#include "zvulkan/vulkanobjects.h"
#include <list>
#include <vector>

class VulkanRenderDevice;
class VkHardwareBuffer;
class VkHardwareDataBuffer;
class VkStreamBuffer;
class IIndexBuffer;
class IVertexBuffer;
class IDataBuffer;

class VkBufferManager
{
public:
	VkBufferManager(VulkanRenderDevice* fb);
	~VkBufferManager();

	void Init(int framesInFlight);
	void Deinit();

	// Points the per-frame stream buffers at the copy for this frame slot.
	void SelectFrameSlot(int slot);

	IVertexBuffer* CreateVertexBuffer();
	IIndexBuffer* CreateIndexBuffer();
	IDataBuffer* CreateDataBuffer(int bindingpoint, bool ssbo, bool needsresize);

	void AddBuffer(VkHardwareBuffer* buffer);
	void RemoveBuffer(VkHardwareBuffer* buffer);

	VkHardwareDataBuffer* ViewpointUBO = nullptr;
	VkHardwareDataBuffer* LightBufferSSO = nullptr;
	VkHardwareDataBuffer* LightNodes = nullptr;
	VkHardwareDataBuffer* LightLines = nullptr;
	VkHardwareDataBuffer* LightList = nullptr;
	VkHardwareDataBuffer* BoneBufferSSO = nullptr;

	std::unique_ptr<VkStreamBuffer> MatrixBuffer;
	std::unique_ptr<VkStreamBuffer> StreamBuffer;

	std::unique_ptr<IIndexBuffer> FanToTrisIndexBuffer;

private:
	void CreateFanToTrisIndexBuffer();

	VulkanRenderDevice* fb = nullptr;

	std::list<VkHardwareBuffer*> Buffers;
};

class VkStreamBuffer
{
public:
	// One copy of the buffer per frame in flight: the CPU writes it in place each frame.
	VkStreamBuffer(VkBufferManager* buffers, size_t structSize, size_t count, int copies);
	~VkStreamBuffer();

	uint32_t NextStreamDataBlock();
	void Reset() { mStreamDataOffset = 0; }
	void SelectCopy(int index) { UniformBuffer = mCopies[index % mCopies.size()]; }

	VkHardwareDataBuffer* UniformBuffer = nullptr;

private:
	std::vector<VkHardwareDataBuffer*> mCopies;
	uint32_t mBlockSize = 0;
	uint32_t mStreamDataOffset = 0;
};
