#pragma once

#include <vulkan/vulkan.h>
#include <boost/noncopyable.hpp>

namespace GfxDriver {

/**
 * Wrapper around VkQueue command queue objects, allowing for submit count tracking,
 * Fence management and synchronization.
 * */
class VulkanQueue : boost::noncopyable {
 public:
  VulkanQueue();
  ~VulkanQueue() = default;

  void init(VkDevice device, uint32_t family_index, uint32_t queue_index);
  VkResult submit(uint32_t submit_count, VkSubmitInfo* submit_info, VkFence fence);
  void waitIdle();

 private:
  VkQueue vk_queue_;
};

}  // namespace GfxDriver
