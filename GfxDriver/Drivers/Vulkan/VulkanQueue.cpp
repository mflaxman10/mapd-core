#include "GfxDriver/Drivers/Vulkan/VulkanQueue.h"

#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"

namespace gfx {

VulkanQueue::VulkanQueue() : vk_queue_(VK_NULL_HANDLE), family_index_{0} {}

VkResult VulkanQueue::submit(uint32_t submit_count,
                             VkSubmitInfo* submit_info,
                             VkFence fence) {
  CHECK(vk_queue_ != VK_NULL_HANDLE);
  return vkQueueSubmit(vk_queue_, submit_count, submit_info, fence);
}

void VulkanQueue::waitIdle() {
  CHECK(vk_queue_);
  VkResult result = vkQueueWaitIdle(vk_queue_);
  // TODO(scb): check for timeout explicitly?
  CHECK_VKRESULT(result, "Error waiting for queue to idle");
}

void VulkanQueue::init(VkDevice device, uint32_t family_index, uint32_t queue_index) {
  vkGetDeviceQueue(device, family_index, queue_index, &vk_queue_);
  family_index_ = family_index;
}

}  // namespace gfx
