#pragma once

#include <memory>
#include <mutex>
#include <unordered_map>

#include <vulkan/vulkan.h>
#include <boost/noncopyable.hpp>

#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"

namespace gfx {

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
struct VulkanAllocation {
 public:
  enum class AllocationType { kGeneric, kExportable };

  explicit VulkanAllocation(VkDevice device, uint64_t size, VkDeviceMemory handle);
  VulkanAllocation() = delete;
  virtual ~VulkanAllocation() = default;

  uint64_t size();

  VkDeviceMemory getHandle() const { return handle_; }

  AllocationType getAllocationType() { return alloc_type_; }

 protected:
  explicit VulkanAllocation(AllocationType alloc_type,
                            VkDevice device,
                            uint64_t size,
                            VkDeviceMemory handle);

  AllocationType const alloc_type_;

  VkDevice device_;
  uint64_t size_;
  VkDeviceMemory handle_;
};

struct VulkanExportableAllocation : public VulkanAllocation {
 public:
  explicit VulkanExportableAllocation(VkDevice device,
                                      uint64_t size,
                                      VkDeviceMemory handle);
  ~VulkanExportableAllocation() override = default;

  int exportHandle();
};

class VulkanMemoryMgr {
 public:
  explicit VulkanMemoryMgr(const VulkanDeviceContext& device);
  ~VulkanMemoryMgr();

  // TODO(scb): This can likely be refactored to use either unique_ptr or a mechanism
  // similar to resource_ptr, but for now using shared_ptr is reasonable to simplify
  // Cuda interop R&D code integration
  std::shared_ptr<VulkanAllocation> alloc(const VkMemoryRequirements& requirements,
                                          VkMemoryPropertyFlags properties,
                                          bool enable_export);
  void free(std::shared_ptr<VulkanAllocation> allocation);

  VkResult rawAlloc(const VkMemoryRequirements& requirements,
                    VkMemoryPropertyFlags properties,
                    bool enable_export,
                    VkDeviceMemory* mem_handle);
  void rawFree(VkDeviceMemory handle);

 private:
  const VulkanDeviceContext& device_;
  VkPhysicalDeviceMemoryProperties mem_properties_;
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

}  // namespace gfx
