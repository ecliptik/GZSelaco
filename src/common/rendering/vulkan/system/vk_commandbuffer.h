#pragma once

#include <zvulkan/vulkandevice.h>
#include <zvulkan/vulkanobjects.h>
#include "zstring.h"

class VulkanRenderDevice;

class VkCommandBufferManager
{
public:
	VkCommandBufferManager(VulkanRenderDevice* fb, VkQueue* queue, int queueFamily, bool uploadOnly = false);
	~VkCommandBufferManager();

	void BeginFrame();

	VulkanCommandBuffer* GetTransferCommands();
	VulkanCommandBuffer* GetDrawCommands();
	std::unique_ptr<VulkanCommandBuffer> CreateUnmanagedCommands();

	void FlushCommands(bool finish, bool lastsubmit = false, bool uploadOnly = false);

	void WaitForCommands(bool finish) { WaitForCommands(finish, false); }
	void WaitForCommands(bool finish, bool uploadOnly);

	void PushGroup(const FString& name);
	void PopGroup();
	void UpdateGpuStats() { UpdateGpuStats(mCurrentSlot); }

	VulkanRenderDevice *GetRenderDevice() { return fb; }

	class DeleteList
	{
	public:
		std::vector<std::unique_ptr<VulkanBuffer>> Buffers;
		std::vector<std::unique_ptr<VulkanSampler>> Samplers;
		std::vector<std::unique_ptr<VulkanImage>> Images;
		std::vector<std::unique_ptr<VulkanImageView>> ImageViews;
		std::vector<std::unique_ptr<VulkanFramebuffer>> Framebuffers;
		std::vector<std::unique_ptr<VulkanAccelerationStructure>> AccelStructs;
		std::vector<std::unique_ptr<VulkanDescriptorPool>> DescriptorPools;
		std::vector<std::unique_ptr<VulkanDescriptorSet>> Descriptors;
		std::vector<std::unique_ptr<VulkanShader>> Shaders;
		std::vector<std::unique_ptr<VulkanCommandBuffer>> CommandBuffers;
		size_t TotalSize = 0;

		void Add(std::unique_ptr<VulkanBuffer> obj) { if (obj) { TotalSize += obj->size; Buffers.push_back(std::move(obj)); } }
		void Add(std::unique_ptr<VulkanSampler> obj) { if (obj) { Samplers.push_back(std::move(obj)); } }
		void Add(std::unique_ptr<VulkanImage> obj) { if (obj) { Images.push_back(std::move(obj)); } }
		void Add(std::unique_ptr<VulkanImageView> obj) { if (obj) { ImageViews.push_back(std::move(obj)); } }
		void Add(std::unique_ptr<VulkanFramebuffer> obj) { if (obj) { Framebuffers.push_back(std::move(obj)); } }
		void Add(std::unique_ptr<VulkanAccelerationStructure> obj) { if (obj) { AccelStructs.push_back(std::move(obj)); } }
		void Add(std::unique_ptr<VulkanDescriptorPool> obj) { if (obj) { DescriptorPools.push_back(std::move(obj)); } }
		void Add(std::unique_ptr<VulkanDescriptorSet> obj) { if (obj) { Descriptors.push_back(std::move(obj)); } }
		void Add(std::unique_ptr<VulkanCommandBuffer> obj) { if (obj) { CommandBuffers.push_back(std::move(obj)); } }
		void Add(std::unique_ptr<VulkanShader> obj) { if (obj) { Shaders.push_back(std::move(obj)); } }
	};

	std::unique_ptr<DeleteList> TransferDeleteList = std::make_unique<DeleteList>();
	std::unique_ptr<DeleteList> DrawDeleteList = std::make_unique<DeleteList>();

	void DeleteFrameObjects(bool uploadOnly = false);

	// With vk_deferframewait, the end-of-frame wait for the GPU is left pending after
	// the present and done here, at the start of the next frame or before any other
	// submit or wait, so game logic between frames overlaps the GPU's work.
	// With more than one frame in flight, this waits for the frame that last used
	// the current frame slot, i.e. the one before the previous frame.
	void FinishPendingFrame();

	bool IsUploadOnly() const { return mIsUploadOnly; }

	// Frames in flight (vk_framesinflight): with 2, the frame just presented is left
	// running on the GPU while the CPU records the next one into the other slot.
	// Each slot has its own submit fences and semaphores, delete lists and timestamp
	// queries; per-frame buffers that the CPU writes are chosen by GetFrameSlot().
	enum { MaxFramesInFlight = 2 };
	int GetFramesInFlight() const { return mFramesInFlight; }
	int GetFrameSlot() const { return mCurrentSlot; }
	// Waits for every frame still in flight before changing the count.
	void SetFramesInFlight(int count);
	// Waits for every presented frame that is still in flight, i.e. all of them but
	// the one being recorded. A no-op with one frame in flight.
	void WaitForFramesInFlight();

private:
	void FlushCommands(VulkanCommandBuffer** commands, size_t count, VkQueue *queue, bool finish, bool lastsubmit);
	void CreateSlotObjects(int slot);
	void WaitForSlot(int slot, bool timeWait);
	void UpdateGpuStats(int slot);

	VulkanRenderDevice* fb = nullptr;
	VkQueue* fbQueue = nullptr;
	bool mIsUploadOnly;

	std::unique_ptr<VulkanCommandPool> mCommandPool;
	std::unique_ptr<VulkanCommandBuffer> mTransferCommands;
	std::unique_ptr<VulkanCommandBuffer> mDrawCommands;

	enum { maxConcurrentSubmitCount = 8 };

	struct TimestampQuery
	{
		FString name;
		uint32_t startIndex;
		uint32_t endIndex;
	};

	enum { MaxTimestampQueries = 100 };

	struct FrameSlot
	{
		std::unique_ptr<VulkanSemaphore> SubmitSemaphore[maxConcurrentSubmitCount];
		std::unique_ptr<VulkanFence> SubmitFence[maxConcurrentSubmitCount];
		VkFence SubmitWaitFences[maxConcurrentSubmitCount];
		int NextSubmit = 0;

		// Set once the slot's frame is presented and its wait left for later.
		bool PendingWait = false;
		// The presented frame's delete lists, freed once its wait is done. Objects queued for
		// deletion after its present (e.g. staging buffers for uploads recorded in the gap)
		// go to the fresh lists and belong to the next frame.
		std::unique_ptr<DeleteList> PendingTransferDeleteList;
		std::unique_ptr<DeleteList> PendingDrawDeleteList;

		std::unique_ptr<VulkanQueryPool> TimestampQueryPool;
		int NextTimestampQuery = 0;
		std::vector<size_t> GroupStack;
		std::vector<TimestampQuery> TimeElapsedQueries;
	};

	FrameSlot mSlots[MaxFramesInFlight];
	int mCurrentSlot = 0;
	int mFramesInFlight = 1;

	// With more than one frame in flight, each frame's last submit signals one of these and
	// the next submit waits for it, so the GPU never starts a frame before the previous one
	// is done (frames only overlap on the CPU side). Alternating two is enough: a submit
	// always consumes the pending one before it signals the other.
	std::unique_ptr<VulkanSemaphore> mFrameChainSemaphores[2];
	int mNextFrameChainSemaphore = 0;
	VulkanSemaphore* mPendingFrameChain = nullptr;
};
