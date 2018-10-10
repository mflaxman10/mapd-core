#ifndef GFXDRIVER_VULKAN_QUEUE_H_
#define GFXDRIVER_VULKAN_QUEUE_H_

#include <vulkan/vulkan.h>

#include "Types.h"

namespace GfxDriver {
namespace Vulkan {

/**
 * Wrapper around VkQueue command queue objects, allowing for submit count tracking,
 * Fence management and synchronization.
 * */
class Queue {
 public:
  Queue();
  ~Queue() = default;

  VkResult submit(uint32_t submitCount, VkSubmitInfo* pSubmitInfo, VkFence fence);
  VkResult present(VkPresentInfoKHR* presentInfo);
  void waitIdle();

  Queue(const Queue&) = delete;
  Queue& operator=(const Queue&) = delete;

 private:
  VkQueue _vkQueue;

  void _init(VkDevice device, uint32_t familyIndex, uint32_t queueIndex);

  friend class Device;
};

}  // namespace Vulkan
}  // namespace GfxDriver

#endif  // GFXDRIVER_VULKAN_QUEUE_H_
