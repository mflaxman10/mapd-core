#include "DeviceMemoryMgr.h"
#include "Device.h"
#include "PhysicalDevice.h"
#include "Result.h"

#include "../../RenderError.h"

#include <iostream>

namespace GfxDriver {
namespace Vulkan {

DeviceMemoryMgr::DeviceMemoryMgr(DeviceShPtr pDevice)
    : _maxAllocationCount(0), _totalAllocationCount(0) {
  _pDevice = pDevice;
  // const VkPhysicalDeviceProperties& dvc_props =
  //     pDevice->getPhysicalDevice()->getProperties();
  // _maxAllocationCount = dvc_props.limits.maxMemoryAllocationCount;

  vkGetPhysicalDeviceMemoryProperties(pDevice->getPhysicalDevice()->getHandle(),
                                      &_memProperties);
}

DeviceMemoryMgr::~DeviceMemoryMgr() {
  _freeAllAllocations();
}

VkResult DeviceMemoryMgr::alloc(const VkMemoryRequirements& req,
                                VkMemoryPropertyFlags props,
                                bool enableExport,
                                VkDeviceMemory* pHandle) {
  std::lock_guard<std::mutex> auto_lock(_allocationLock);

  RUNTIME_EX_ASSERT(_totalAllocationCount < _maxAllocationCount,
                    "Unable to allocate device memory: Max allocation count reached!");
  auto pDevice = _pDevice.lock();
  RUNTIME_EX_ASSERT(pDevice,
                    "Unable to free device memory allocations: Device pointer expired");

  VkMemoryAllocateInfo alloc_info = {};
  alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  alloc_info.allocationSize = req.size;
  alloc_info.memoryTypeIndex = _findProperties(req.memoryTypeBits, props);

  VkExportMemoryAllocateInfo export_info = {};
  if (enableExport) {
    export_info.sType = VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO;
    export_info.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
    alloc_info.pNext = &export_info;
  }

  CHECK_VKRESULT(vkAllocateMemory(pDevice->getHandle(), &alloc_info, nullptr, pHandle),
                 "Error allocating device memory");

  _allocationMap.insert({*pHandle, req.size});
  _totalAllocationCount++;

  return VK_SUCCESS;
}

void DeviceMemoryMgr::free(VkDeviceMemory handle) {
  std::lock_guard<std::mutex> auto_lock(_allocationLock);
  if (handle != VK_NULL_HANDLE) {
    auto it = _allocationMap.find(handle);
    if (it != _allocationMap.end()) {
      _totalAllocationSize -= it->second;
      _totalAllocationCount--;
      if (auto pDevice = _pDevice.lock()) {
        vkFreeMemory(pDevice->getHandle(), handle, nullptr);
        _allocationMap.erase(handle);
      } else {
        THROW_RUNTIME_EX(
            "Unable to free device memory allocations: Device pointer expired");
      }
    }
  } else {
    // TODO(scb): check/throw?
    LOG(WARNING) << "Unable to free untracked memory block, double free?";
  }
}

void DeviceMemoryMgr::_freeAllAllocations() {
  std::lock_guard<std::mutex> auto_lock(_allocationLock);
  if (_allocationMap.empty()) {
    return;
  }

  // We should never get here as owners of the allocated blocks should have already freed
  // them. If we get to this point something is likely leaking allocation blocks
  LOG(WARNING) << "Vulkan memory manager has outstanding allocations on shutdown";
  if (auto pDevice = _pDevice.lock()) {
    for (auto allocation : _allocationMap) {
      _totalAllocationCount--;
      _totalAllocationSize -= allocation.second;
      vkFreeMemory(pDevice->getHandle(), allocation.first, nullptr);
    }
  } else {
    THROW_RUNTIME_EX("Unable to free device memory allocations: Device pointer expired");
  }

  // TODO: verify counts and sizes are zero!
  _allocationMap.clear();
}

// Find a memory in `memoryTypeBitsRequirement` that includes all of `requiredProperties`
uint32_t DeviceMemoryMgr::_findProperties(uint32_t memTypeBitsRequirement,
                                          VkMemoryPropertyFlags requiredProps) {
  for (uint32_t memoryIndex = 0; memoryIndex < _memProperties.memoryTypeCount;
       ++memoryIndex) {
    const uint32_t memoryTypeBits = (1 << memoryIndex);
    const bool isRequiredType = memTypeBitsRequirement & memoryTypeBits;
    const VkMemoryPropertyFlags properties =
        _memProperties.memoryTypes[memoryIndex].propertyFlags;
    const bool hasRequiredProperties = (properties & requiredProps) == requiredProps;

    if (isRequiredType && hasRequiredProperties) {
      return memoryIndex;
    }
  }

  THROW_RUNTIME_EX("Failed to find suitable device memory type.");
  return 0;
}

}  // namespace Vulkan
}  // namespace GfxDriver