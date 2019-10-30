#pragma once

#include <memory>
#include <mutex>
#include <unordered_map>

#include <vulkan/vulkan.h>
#include <boost/noncopyable.hpp>

#include "GfxDriver/Drivers/Vulkan/Types.h"

namespace GfxDriver {
namespace Vulkan {

/**
 * Basic memory manager.
 *
 * This is a simple, naive device memory manager, that just allocates device memory
 * as it is requested. It makes no effort at creating pools, allocating from pages
 * or anything. It will need to be replaced with a proper page based manager
 * before moving into production. AMD has an open source allocation manager that
 * we should evaluate:
 * https://gpuopen.com/gaming-product/vulkan-memory-allocator/
 * https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator/tree/v2.1.0
 *
 * */

class DeviceMemoryMgr : boost::noncopyable {
 public:
  explicit DeviceMemoryMgr(const Device& device);
  DeviceMemoryMgr() = delete;
  ~DeviceMemoryMgr();

  VkResult alloc(const VkMemoryRequirements& requirements,
                 VkMemoryPropertyFlags properties,
                 bool enable_export,
                 VkDeviceMemory* mem_handle);
  void free(VkDeviceMemory handle);

 private:
  const Device& device_;
  VkPhysicalDeviceMemoryProperties mem_properties_;
  uint32_t max_allocation_count_;
  uint32_t total_allocation_count_;
  VkDeviceSize total_allocation_size_;
  std::mutex allocation_lock_;

  using AllocationMap = std::unordered_map<VkDeviceMemory, VkDeviceSize>;
  AllocationMap allocation_map_;

  uint32_t findProperties(uint32_t mem_type_bits_requirement,
                          VkMemoryPropertyFlags required_props);
  void freeAllAllocations();
};

}  // namespace Vulkan
}  // namespace GfxDriver
