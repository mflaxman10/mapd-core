#pragma once

#include <vulkan/vulkan.h>
#include <boost/noncopyable.hpp>

namespace gfx {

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

  uint32_t getFamilyIndices() const { return family_index_; }

 private:
  VkQueue vk_queue_;
  uint32_t family_index_;
};

}  // namespace gfx
