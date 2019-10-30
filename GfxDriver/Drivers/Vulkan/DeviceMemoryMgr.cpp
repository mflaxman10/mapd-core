#include "GfxDriver/Drivers/Vulkan/DeviceMemoryMgr.h"

#include <iostream>

#include "GfxDriver/Drivers/Vulkan/Device.h"
#include "GfxDriver/Drivers/Vulkan/PhysicalDevice.h"
#include "GfxDriver/Drivers/Vulkan/Result.h"
#include "GfxDriver/RenderError.h"

namespace GfxDriver {
namespace Vulkan {

DeviceMemoryMgr::DeviceMemoryMgr(const Device& device)
    : device_(device), max_allocation_count_(0), total_allocation_count_(0) {
  // const VkPhysicalDeviceProperties& dvc_props =
  //     pDevice->getPhysicalDevice()->getProperties();
  // max_allocation_count_ = dvc_props.limits.maxMemoryAllocationCount;

  vkGetPhysicalDeviceMemoryProperties(device.getPhysicalDevice().getHandle(),
                                      &mem_properties_);
}

DeviceMemoryMgr::~DeviceMemoryMgr() {
  freeAllAllocations();
}

VkResult DeviceMemoryMgr::alloc(const VkMemoryRequirements& req,
                                VkMemoryPropertyFlags props,
                                bool enable_export,
                                VkDeviceMemory* mem_handle) {
  std::lock_guard<std::mutex> auto_lock(allocation_lock_);

  RUNTIME_EX_ASSERT(total_allocation_count_ < max_allocation_count_,
                    "Unable to allocate device memory: Max allocation count reached!");

  VkMemoryAllocateInfo alloc_info = {};
  alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  alloc_info.allocationSize = req.size;
  alloc_info.memoryTypeIndex = findProperties(req.memoryTypeBits, props);

  VkExportMemoryAllocateInfo export_info = {};
  if (enable_export) {
    export_info.sType = VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO;
    export_info.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
    alloc_info.pNext = &export_info;
  }

  CHECK_VKRESULT(vkAllocateMemory(device_.getHandle(), &alloc_info, nullptr, mem_handle),
                 "Error allocating device memory");

  allocation_map_.insert({*mem_handle, req.size});
  total_allocation_count_++;

  return VK_SUCCESS;
}

void DeviceMemoryMgr::free(VkDeviceMemory handle) {
  std::lock_guard<std::mutex> auto_lock(allocation_lock_);
  if (handle != VK_NULL_HANDLE) {
    auto it = allocation_map_.find(handle);
    if (it != allocation_map_.end()) {
      total_allocation_size_ -= it->second;
      total_allocation_count_--;
      vkFreeMemory(device_.getHandle(), handle, nullptr);
      allocation_map_.erase(handle);
    }
  } else {
    // TODO(scb): check/throw?
    LOG(WARNING) << "Unable to free untracked memory block, double free?";
  }
}

void DeviceMemoryMgr::freeAllAllocations() {
  std::lock_guard<std::mutex> auto_lock(allocation_lock_);
  if (allocation_map_.empty()) {
    return;
  }

  // We should never get here as owners of the allocated blocks should have already freed
  // them. If we get to this point something is likely leaking allocation blocks
  LOG(WARNING) << "Vulkan memory manager has outstanding allocations on shutdown";
  for (auto allocation : allocation_map_) {
    total_allocation_count_--;
    total_allocation_size_ -= allocation.second;
    vkFreeMemory(device_.getHandle(), allocation.first, nullptr);
  }

  // TODO: verify counts and sizes are zero!
  allocation_map_.clear();
}

// Find a memory in `memoryTypeBitsRequirement` that includes all of `requiredProperties`
uint32_t DeviceMemoryMgr::findProperties(uint32_t mem_type_bits_requirement,
                                         VkMemoryPropertyFlags required_props) {
  for (uint32_t memory_index = 0; memory_index < mem_properties_.memoryTypeCount;
       ++memory_index) {
    const uint32_t memory_type_bits = (1 << memory_index);
    const bool is_required_type = mem_type_bits_requirement & memory_type_bits;
    const VkMemoryPropertyFlags properties =
        mem_properties_.memoryTypes[memory_index].propertyFlags;
    const bool has_required_properties = (properties & required_props) == required_props;

    if (is_required_type && has_required_properties) {
      return memory_index;
    }
  }

  THROW_RUNTIME_EX("Failed to find suitable device memory type.");
  return 0;
}

}  // namespace Vulkan
}  // namespace GfxDriver
