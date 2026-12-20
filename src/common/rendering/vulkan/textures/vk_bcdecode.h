#pragma once

#include <zvulkan/vulkanobjects.h>
#include <stddef.h>
#include <stdint.h>

class VulkanDevice;

// Block-compressed textures (BC1, BC3, BC7) on devices that can't sample them,
// such as the iOS simulator's Metal. There the compressed mip chain is decoded
// to RGBA8 on the CPU before upload. Devices that sample a BC format upload it
// as before.

// Checks which BC formats the device can sample. Call once, before any texture loads.
void VkBCQuerySupport(VulkanDevice *device);

// The format a texture stored in fmt is uploaded in: fmt itself, or the RGBA8
// format it decodes to when the device can't sample fmt.
VkFormat VkBCUploadFormat(VkFormat fmt);

// Byte size of one w x h mip level of a texture uploaded in fmt (a BC format or
// a decoded RGBA8 one). BC sizes are worked out as the upload code always has.
size_t VkBCMipSize(VkFormat fmt, uint32_t w, uint32_t h);

// When the device can't sample fmt, replaces pixels (a malloc'ed mip chain of
// numMips levels, totalSize bytes) with its RGBA8 decode and updates baseSize
// (the first level's size) and totalSize. Returns the format to upload in.
VkFormat VkBCDecodeIfUnsupported(VkFormat fmt, unsigned char *&pixels, size_t &baseSize, size_t &totalSize, int w, int h, int numMips);
