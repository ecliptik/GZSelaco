/*
** vk_bcdecode.cpp
** CPU decoding of BC1, BC3 and BC7 textures for Vulkan devices that can't
** sample them (the iOS simulator). See vk_bcdecode.h.
*/

#include "vk_bcdecode.h"
#include <zvulkan/vulkandevice.h>
#include "printf.h"

#include <algorithm>
#include <stdlib.h>
#include <string.h>

// bcdec by Sergii Kudlai, MIT or Unlicense (see docs/licenses/bcdec.txt).
#define BCDEC_STATIC
#define BCDEC_IMPLEMENTATION
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "bcdec/bcdec.h"
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

// The BC formats Selaco's DDS textures and lightmaps use
static const VkFormat BCFormats[] = {
	VK_FORMAT_BC1_RGB_UNORM_BLOCK, VK_FORMAT_BC1_RGB_SRGB_BLOCK,
	VK_FORMAT_BC1_RGBA_UNORM_BLOCK, VK_FORMAT_BC1_RGBA_SRGB_BLOCK,
	VK_FORMAT_BC3_UNORM_BLOCK, VK_FORMAT_BC3_SRGB_BLOCK,
	VK_FORMAT_BC7_UNORM_BLOCK, VK_FORMAT_BC7_SRGB_BLOCK,
};

// Set by VkBCQuerySupport for each BC format the device can't sample;
// indexed by VkFormat (the BC formats are all below VK_FORMAT_BC7_SRGB_BLOCK + 1).
static bool NeedsDecode[VK_FORMAT_BC7_SRGB_BLOCK + 1];

void VkBCQuerySupport(VulkanDevice *device)
{
	int missing = 0;
	for (VkFormat fmt : BCFormats)
	{
		VkFormatProperties props = {};
		vkGetPhysicalDeviceFormatProperties(device->PhysicalDevice.Device, fmt, &props);
		NeedsDecode[fmt] = !(props.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT);
		if (NeedsDecode[fmt]) missing++;
	}
	if (missing)
		Printf("Vulkan: %d BC texture formats can't be sampled; they are decoded to RGBA8 on the CPU\n", missing);
}

static bool IsDecodedFormat(VkFormat fmt)
{
	return (int)fmt >= 0 && (int)fmt < (int)(sizeof(NeedsDecode) / sizeof(NeedsDecode[0])) && NeedsDecode[fmt];
}

static bool IsSRGB(VkFormat fmt)
{
	return fmt == VK_FORMAT_BC1_RGB_SRGB_BLOCK || fmt == VK_FORMAT_BC1_RGBA_SRGB_BLOCK || fmt == VK_FORMAT_BC3_SRGB_BLOCK || fmt == VK_FORMAT_BC7_SRGB_BLOCK;
}

VkFormat VkBCUploadFormat(VkFormat fmt)
{
	if (!IsDecodedFormat(fmt)) return fmt;
	return IsSRGB(fmt) ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
}

size_t VkBCMipSize(VkFormat fmt, uint32_t w, uint32_t h)
{
	if (fmt == VK_FORMAT_R8G8B8A8_UNORM || fmt == VK_FORMAT_R8G8B8A8_SRGB)
		return (size_t)w * h * 4;
	const uint32_t blockSize = fmt == VK_FORMAT_BC1_RGB_UNORM_BLOCK ? 8 : 16;
	return (size_t)std::max(1u, (w + 3) / 4) * std::max(1u, (h + 3) / 4) * blockSize;
}

// The real size of one compressed level, for reading the source chain
static size_t BlockLevelSize(VkFormat fmt, int w, int h)
{
	const bool bc1 = fmt >= VK_FORMAT_BC1_RGB_UNORM_BLOCK && fmt <= VK_FORMAT_BC1_RGBA_SRGB_BLOCK;
	return (size_t)std::max(1, (w + 3) / 4) * std::max(1, (h + 3) / 4) * (bc1 ? BCDEC_BC1_BLOCK_SIZE : BCDEC_BC7_BLOCK_SIZE);
}

static void DecodeBlock(VkFormat fmt, const unsigned char *block, unsigned char *out, int pitch)
{
	switch (fmt)
	{
	case VK_FORMAT_BC1_RGB_UNORM_BLOCK: case VK_FORMAT_BC1_RGB_SRGB_BLOCK:
	case VK_FORMAT_BC1_RGBA_UNORM_BLOCK: case VK_FORMAT_BC1_RGBA_SRGB_BLOCK:
		bcdec_bc1(block, out, pitch);
		break;
	case VK_FORMAT_BC3_UNORM_BLOCK: case VK_FORMAT_BC3_SRGB_BLOCK:
		bcdec_bc3(block, out, pitch);
		break;
	default:
		bcdec_bc7(block, out, pitch);
		break;
	}
}

// Decodes one level of w x h into dest (w * 4 bytes per row)
static void DecodeLevel(VkFormat fmt, const unsigned char *data, int w, int h, unsigned char *dest)
{
	const int bw = (w + 3) / 4, bh = (h + 3) / 4, pitch = w * 4;
	const size_t blockBytes = BlockLevelSize(fmt, 4, 4);
	unsigned char edge[4 * 4 * 4];
	for (int by = 0; by < bh; by++)
	{
		for (int bx = 0; bx < bw; bx++)
		{
			const unsigned char *block = data + ((size_t)by * bw + bx) * blockBytes;
			unsigned char *out = dest + (size_t)by * 4 * pitch + bx * 16;
			const int cw = std::min(4, w - bx * 4), ch = std::min(4, h - by * 4);
			if (cw == 4 && ch == 4)
			{
				DecodeBlock(fmt, block, out, pitch);
			}
			else
			{
				// Partial block at the right or bottom edge: decode aside, copy the part inside the texture
				DecodeBlock(fmt, block, edge, 16);
				for (int y = 0; y < ch; y++) memcpy(out + (size_t)y * pitch, edge + y * 16, cw * 4);
			}
		}
	}
}

VkFormat VkBCDecodeIfUnsupported(VkFormat fmt, unsigned char *&pixels, size_t &baseSize, size_t &totalSize, int w, int h, int numMips)
{
	if (!IsDecodedFormat(fmt) || !pixels) return fmt;

	// Count the levels the data holds and the decoded size
	size_t inPos = 0, outSize = 0;
	int levels = 0;
	for (int mw = w, mh = h; levels < std::max(1, numMips); levels++, mw = std::max(1, mw >> 1), mh = std::max(1, mh >> 1))
	{
		const size_t size = BlockLevelSize(fmt, mw, mh);
		if (totalSize - inPos < size) break;
		inPos += size;
		outSize += (size_t)mw * mh * 4;
	}
	if (levels == 0) return fmt;

	unsigned char *out = (unsigned char *)malloc(outSize);
	if (!out) return fmt;
	inPos = 0;
	size_t outPos = 0;
	for (int i = 0, mw = w, mh = h; i < levels; i++, mw = std::max(1, mw >> 1), mh = std::max(1, mh >> 1))
	{
		DecodeLevel(fmt, pixels + inPos, mw, mh, out + outPos);
		inPos += BlockLevelSize(fmt, mw, mh);
		outPos += (size_t)mw * mh * 4;
	}

	free(pixels);
	pixels = out;
	baseSize = (size_t)w * h * 4;
	totalSize = outSize;
	return VkBCUploadFormat(fmt);
}
