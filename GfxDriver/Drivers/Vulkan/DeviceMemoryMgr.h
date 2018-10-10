#ifndef GFXDRIVER_VULKAN_DEVICE_MEMORY_MGR_H_
#define GFXDRIVER_VULKAN_DEVICE_MEMORY_MGR_H_

#include <vulkan/vulkan.h>

#include "Types.h"

#include <memory>
#include <mutex>
#include <unordered_map>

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

class DeviceMemoryMgr {
 public:
  explicit DeviceMemoryMgr(DeviceShPtr pDevice);
  ~DeviceMemoryMgr();

  VkResult alloc(const VkMemoryRequirements& requirements,
                 VkMemoryPropertyFlags properties,
                 bool enableExport,
                 VkDeviceMemory* pMemHandle);
  void free(VkDeviceMemory handle);

  DeviceMemoryMgr() = delete;
  DeviceMemoryMgr(const DeviceMemoryMgr&) = delete;
  const DeviceMemoryMgr operator=(const DeviceMemoryMgr&) = delete;

 private:
  DeviceWkPtr _pDevice;
  VkPhysicalDeviceMemoryProperties _memProperties;
  uint32_t _maxAllocationCount;
  uint32_t _totalAllocationCount;
  VkDeviceSize _totalAllocationSize;
  std::mutex _allocationLock;

  using AllocationMap = std::unordered_map<VkDeviceMemory, VkDeviceSize>;
  AllocationMap _allocationMap;

  uint32_t _findProperties(uint32_t memTypeBitsRequirement,
                           VkMemoryPropertyFlags requiredProps);
  void _freeAllAllocations();
};

}  // namespace Vulkan
}  // namespace GfxDriver

#endif  // GFXDRIVER_VULKAN_DEVICE_MEMORY_MGR_H_
