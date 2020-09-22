#pragma once

#include "GfxDriver/Drivers/Vulkan/Resources/VulkanBaseBuffer.h"

namespace gfx {

struct VulkanBaseBufferInternalsAccessor {
 protected:
  static VkDeviceMemory getVkDeviceMemory(VulkanBaseBuffer& buffer) {
    return buffer.vk_device_memory_;
  }

  static const VkDeviceMemory getVkDeviceMemory(const VulkanBaseBuffer& buffer) {
    return buffer.vk_device_memory_;
  }
};

}  // namespace gfx
