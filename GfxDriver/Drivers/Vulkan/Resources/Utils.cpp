#include "GfxDriver/Drivers/Vulkan/Resources/Utils.h"

#include "Shared/Logger.h"

namespace gfx {

// this will probably need to be moved to a shared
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

}  // namespace gfx
