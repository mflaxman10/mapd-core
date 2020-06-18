#include "GfxDriver/Drivers/Vulkan/Resources/Utils.h"

#include "Shared/Logger.h"

namespace gfx {

VkFormat pixel_format_to_vk_format(PixelFormat pixel_format) {
  switch (pixel_format) {
    case PixelFormat::kR8:
      return VK_FORMAT_R8_UNORM;
    case PixelFormat::kRG8:
      return VK_FORMAT_R8G8_UNORM;
    case PixelFormat::kRGB8:
      return VK_FORMAT_R8G8B8_UNORM;
    case PixelFormat::kRGBA8:
      return VK_FORMAT_R8G8B8A8_UNORM;
    case PixelFormat::kR32UI:
      return VK_FORMAT_R32_UINT;
    case PixelFormat::kR32I:
      return VK_FORMAT_R32_SINT;
    case PixelFormat::kDepth24:
      return VK_FORMAT_X8_D24_UNORM_PACK32;
    case PixelFormat::kDepth32F:
      return VK_FORMAT_D32_SFLOAT;
    case PixelFormat::kDepth24Stencil8:
      return VK_FORMAT_D24_UNORM_S8_UINT;
    case PixelFormat::kDepth32FStencil8:
      return VK_FORMAT_D32_SFLOAT_S8_UINT;
    case PixelFormat::kCOUNT:
      CHECK(false);
  }
  return VK_FORMAT_UNDEFINED;
}

VkImageAspectFlags pixel_format_to_vk_image_aspect_flags(PixelFormat pixel_format) {
  switch (pixel_format) {
    case PixelFormat::kR8:
    case PixelFormat::kRG8:
    case PixelFormat::kRGB8:
    case PixelFormat::kRGBA8:
    case PixelFormat::kR32UI:
    case PixelFormat::kR32I:
      return VK_IMAGE_ASPECT_COLOR_BIT;
    case PixelFormat::kDepth24:
    case PixelFormat::kDepth32F:
      return VK_IMAGE_ASPECT_DEPTH_BIT;
    case PixelFormat::kDepth24Stencil8:
    case PixelFormat::kDepth32FStencil8:
      return VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    case PixelFormat::kCOUNT:
      CHECK(false);
  }
  return VkImageAspectFlags{};
}

VkFilter sampler_filter_mode_to_vk_filter(SamplerFilterMode sampler_filter_mode) {
  switch (sampler_filter_mode) {
    case SamplerFilterMode::kLinear:
      return VK_FILTER_LINEAR;
    case SamplerFilterMode::kNearest:
      return VK_FILTER_NEAREST;
  }
  return VK_FILTER_NEAREST;
}

VkSamplerAddressMode sampler_wrap_mode_to_vk_sampler_address_mode(
    SamplerWrapMode sampler_wrap_mode) {
  switch (sampler_wrap_mode) {
    case SamplerWrapMode::kRepeat:
      return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    case SamplerWrapMode::kMirrorRepeat:
      return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    case SamplerWrapMode::kClampEdge:
      return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    case SamplerWrapMode::kClampBorder:
      return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    case SamplerWrapMode::kCOUNT:
      CHECK(false);
  }
  return VK_SAMPLER_ADDRESS_MODE_REPEAT;
}

}  // namespace gfx
