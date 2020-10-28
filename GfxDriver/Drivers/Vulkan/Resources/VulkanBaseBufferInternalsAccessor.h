#pragma once

#include "GfxDriver/Drivers/Vulkan/Resources/VulkanBaseBuffer.h"

namespace gfx {

struct VulkanBaseBufferInternalsAccessor {
 protected:
  static VkDeviceMemory getVkDeviceMemory(VulkanBaseBuffer& buffer) {
    return buffer.vulkan_allocation_->getHandle();
  }

  static const VkDeviceMemory getVkDeviceMemory(const VulkanBaseBuffer& buffer) {
    return buffer.vulkan_allocation_->getHandle();
  }
};

}  // namespace gfx
