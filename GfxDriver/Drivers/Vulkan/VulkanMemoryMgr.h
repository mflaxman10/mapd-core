#pragma once

#include <memory>
#include <mutex>
#include <unordered_map>

#include <vulkan/vulkan.h>
#include <boost/noncopyable.hpp>

#include "GfxDriver/DeviceMemoryMgr.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"

namespace GfxDriver {

class VulkanDeviceContext;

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
struct VkAllocation : public DeviceMemoryMgr::Allocation {
 public:
  explicit VkAllocation(VkDevice device, uint64_t size, VkDeviceMemory handle);
  VkAllocation() = delete;
  ~VkAllocation() final;

  uint64_t size() final;
  int exportHandle() final;

  VkDeviceMemory getHandle() const { return handle_; }

 private:
  VkDevice device_;
  uint64_t size_;
  VkDeviceMemory handle_;
};

class VulkanMemoryMgr : public DeviceMemoryMgr {
 public:
  explicit VulkanMemoryMgr(const VulkanDeviceContext& device);
  ~VulkanMemoryMgr() final;

  // TODO(scb): This can likely be refactored to use either unique_ptr or a mechanism
  // similar to resource_ptr, but for now using shared_ptr is reasonable to simplify
  // Cuda interop R&D code integration
  std::shared_ptr<DeviceMemoryMgr::Allocation> allocExportable(uint64_t size) final;
  void freeAllocation(std::shared_ptr<DeviceMemoryMgr::Allocation> allocation) final;

  VkResult alloc(const VkMemoryRequirements& requirements,
                 VkMemoryPropertyFlags properties,
                 bool enable_export,
                 VkDeviceMemory* mem_handle);
  void free(VkDeviceMemory handle);

 private:
  const VulkanDeviceContext& device_;
  VkPhysicalDeviceMemoryProperties mem_properties_;
  uint32_t max_allocation_count_;
  uint32_t total_allocation_count_;
  VkDeviceSize total_allocation_size_;
  std::mutex allocation_lock_;

  uint32_t ext_mem_type_index_;

  using AllocationMap = std::unordered_map<VkDeviceMemory, VkDeviceSize>;
  AllocationMap allocation_map_;

  uint32_t findProperties(uint32_t mem_type_bits_requirement,
                          VkMemoryPropertyFlags required_props);
  void freeAllAllocations();
};

}  // namespace GfxDriver
