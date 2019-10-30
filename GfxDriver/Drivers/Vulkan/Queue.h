#pragma once

#include <vulkan/vulkan.h>
#include <boost/noncopyable.hpp>

#include "GfxDriver/Drivers/Vulkan/Types.h"

namespace GfxDriver {
namespace Vulkan {

/**
 * Wrapper around VkQueue command queue objects, allowing for submit count tracking,
 * Fence management and synchronization.
 * */
class Queue : boost::noncopyable {
 public:
  Queue();
  ~Queue() = default;

  VkResult submit(uint32_t submit_count, VkSubmitInfo* submit_info, VkFence fence);
  void waitIdle();

 private:
  VkQueue vk_queue_;

  void init(VkDevice device, uint32_t family_index, uint32_t queue_index);

  friend class Device;
};

}  // namespace Vulkan
}  // namespace GfxDriver
