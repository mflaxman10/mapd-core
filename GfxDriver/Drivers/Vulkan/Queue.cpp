#include "Queue.h"
#include "Result.h"

namespace GfxDriver {
namespace Vulkan {

Queue::Queue() : _vkQueue(VK_NULL_HANDLE) {}

VkResult Queue::submit(uint32_t submitCount, VkSubmitInfo* pSubmitInfo, VkFence fence) {
  CHECK(_vkQueue != VK_NULL_HANDLE);
  return vkQueueSubmit(_vkQueue, submitCount, pSubmitInfo, fence);
}

VkResult Queue::present(VkPresentInfoKHR* presentInfo) {
  CHECK(_vkQueue != VK_NULL_HANDLE);
  return vkQueuePresentKHR(_vkQueue, presentInfo);
}

void Queue::waitIdle() {
  CHECK(_vkQueue);
  VkResult result = vkQueueWaitIdle(_vkQueue);
  // TODO(scb): check for timeout explicitly?
  CHECK_VKRESULT(result, "Error waiting for queue to idle");
}

void Queue::_init(VkDevice device, uint32_t familyIndex, uint32_t queueIndex) {
  vkGetDeviceQueue(device, familyIndex, queueIndex, &_vkQueue);
}

}  // namespace Vulkan
}  // namespace GfxDriver