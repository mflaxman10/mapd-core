#pragma once

#include <vulkan/vulkan.h>

#include "GfxDriver/Resources/Enums.h"

namespace gfx {

VkFormat pixel_format_to_vk_format(PixelFormat pixel_format);

}  // namespace gfx
