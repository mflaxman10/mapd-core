#include "GfxDriver/Drivers/Vulkan/Queue.h"

#include "GfxDriver/Drivers/Vulkan/Result.h"

namespace GfxDriver {
namespace Vulkan {

Queue::Queue() : vk_queue_(VK_NULL_HANDLE) {}

VkResult Queue::submit(uint32_t submit_count, VkSubmitInfo* submit_info, VkFence fence) {
  CHECK(vk_queue_ != VK_NULL_HANDLE);
  return vkQueueSubmit(vk_queue_, submit_count, submit_info, fence);
}

void Queue::waitIdle() {
  CHECK(vk_queue_);
  VkResult result = vkQueueWaitIdle(vk_queue_);
  // TODO(scb): check for timeout explicitly?
  CHECK_VKRESULT(result, "Error waiting for queue to idle");
}

void Queue::init(VkDevice device, uint32_t family_index, uint32_t queue_index) {
  vkGetDeviceQueue(device, family_index, queue_index, &vk_queue_);
}

}  // namespace Vulkan
}  // namespace GfxDriver
