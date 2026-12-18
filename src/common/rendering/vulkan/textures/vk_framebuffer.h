
#pragma once

#include "zvulkan/vulkanobjects.h"
#include <array>
#include <map>
#include <vector>

class VulkanRenderDevice;
enum class PPFilterMode;
enum class PPWrapMode;

class VkFramebufferManager
{
public:
	VkFramebufferManager(VulkanRenderDevice* fb);
	~VkFramebufferManager();

	void AcquireImage();
	void QueuePresent();

	std::map<int, std::unique_ptr<VulkanFramebuffer>> Framebuffers;

	std::shared_ptr<VulkanSwapChain> SwapChain;
	int PresentImageIndex = -1;

	// One per frame slot: with two frames in flight the previous frame's submit may not have
	// waited on its semaphore yet when the next acquire signals (VUID-vkAcquireNextImageKHR-semaphore-01779).
	std::unique_ptr<VulkanSemaphore> SwapChainImageAvailableSemaphores[2];
	VulkanSemaphore* GetImageAvailableSemaphore();
	// One per swapchain image: presenting image N may still hold its semaphore
	// when the next frame's submit signals, so a single shared one is reused too
	// early (VUID-vkQueueSubmit-pSignalSemaphores-00067).
	std::vector<std::unique_ptr<VulkanSemaphore>> RenderFinishedSemaphores;
	VulkanSemaphore* GetRenderFinishedSemaphore() { return RenderFinishedSemaphores[PresentImageIndex].get(); }

private:
	VulkanRenderDevice* fb = nullptr;
	int CurrentWidth = 0;
	int CurrentHeight = 0;
	bool CurrentVSync = false;
	bool CurrentHdr = false;
	bool CurrentExclusiveFullscreen = false;
	int CurrentFramesInFlight = 1;
};
