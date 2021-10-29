#include "GfxDriver/Drivers/Vulkan/VulkanQueue.h"

#include "GfxDriver/Drivers/Vulkan/VulkanDebugUtils.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"

namespace gfx {

VulkanQueue::VulkanQueue(VulkanDeviceContext& device_ctx)
    : device_ctx_{device_ctx}
    , vk_queue_{VK_NULL_HANDLE}
    , family_index_{0}
    , is_device_lost_{false} {}

void VulkanQueue::submit(uint32_t submit_count,
                         VkSubmitInfo* submit_info,
                         VkFence fence,
                         const std::string_view name) {
  CHECK(vk_queue_ != VK_NULL_HANDLE);
  if (!is_device_lost_) {
    device_ctx_.getDebugUtils().beginQueueLabel(vk_queue_, name);
    auto result = vkQueueSubmit(vk_queue_, submit_count, submit_info, fence);
    device_ctx_.getDebugUtils().endQueueLabel(vk_queue_);
    if (result == VK_ERROR_DEVICE_LOST) {
      is_device_lost_ = true;
      device_ctx_.handleDeviceLost(false);
    } else {
      CHECK_VKRESULT(result, "Error submitting command buffers");
    }
  }
}

void VulkanQueue::waitIdle() {
  CHECK(vk_queue_);
  if (!is_device_lost_) {
    VkResult result = vkQueueWaitIdle(vk_queue_);
    if (result == VK_ERROR_DEVICE_LOST) {
      is_device_lost_ = true;
      device_ctx_.handleDeviceLost(false);
    } else {
      CHECK_VKRESULT(result, "Error waiting for queue to idle");
    }
  }
}

void VulkanQueue::init(VkDevice device,
                       uint32_t family_index,
                       uint32_t queue_index,
                       const std::string& queue_name) {
  vkGetDeviceQueue(device, family_index, queue_index, &vk_queue_);
  family_index_ = family_index;
  device_ctx_.nameVulkanObject(VK_OBJECT_TYPE_QUEUE, vk_queue_, queue_name);
}

}  // namespace gfx
