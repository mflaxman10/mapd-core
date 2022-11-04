#pragma once

#include <vector>

#include <vulkan/vulkan.h>

#include "GfxDriver/Pipeline/Types.h"

namespace gfx {

std::vector<VkPushConstantRange> push_constant_ranges_to_vk_push_constant_ranges(
    const PushConstantRanges& ranges);

}
