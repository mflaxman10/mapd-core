#include "GfxDriver/Drivers/Vulkan/VulkanMemoryMgr.h"

#include <fcntl.h>

#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
#include "GfxDriver/RenderError.h"

#define COUT_DEBUG 0
#if COUT_DEBUG
#include <iostream>
#endif

namespace gfx {

static PFN_vkGetMemoryFdKHR fpGetMemoryFdKHR = nullptr;

VulkanAllocation::VulkanAllocation(VkDevice device, uint64_t size, VkDeviceMemory handle)
    : VulkanAllocation(AllocationType::kGeneric, device, size, handle) {}

VulkanAllocation::VulkanAllocation(AllocationType alloc_type,
                                   VkDevice device,
                                   uint64_t size,
                                   VkDeviceMemory handle)
    : alloc_type_{alloc_type}, device_{device}, size_{size}, handle_{handle} {}

uint64_t VulkanAllocation::size() {
  return size_;
}

VulkanMemoryMgr::VulkanMemoryMgr(const VulkanDeviceContext& device)
    : device_{device}, total_allocation_count_{0}, ext_mem_type_index_{0} {
  vkGetPhysicalDeviceMemoryProperties(device_.getPhysicalDevice().getHandle(),
                                      &mem_properties_);

  fpGetMemoryFdKHR =
      (PFN_vkGetMemoryFdKHR)vkGetDeviceProcAddr(device.getHandle(), "vkGetMemoryFdKHR");

  RUNTIME_EX_ASSERT(fpGetMemoryFdKHR, "Failed to get function pointer vkGetMemoryFdKHR");

  // Get the memory type to use for external memory allocations
  VkBufferCreateInfo buffer_info{};
  buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  buffer_info.size = 256;  // TODO(scb): can this be empty?
  buffer_info.usage =
      VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
  buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

  auto const device_handle = device_.getHandle();
  VkBuffer buffer = VK_NULL_HANDLE;
  auto result = vkCreateBuffer(device_handle, &buffer_info, nullptr, &buffer);
  CHECK_VKRESULT(result, "Creating temporary buffer to get memory type bits");

  VkMemoryRequirements req;
  vkGetBufferMemoryRequirements(device_handle, buffer, &req);
  VkMemoryPropertyFlags props = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
  ext_mem_type_index_ = findProperties(req.memoryTypeBits, props);

  if (buffer != VK_NULL_HANDLE) {
    vkDestroyBuffer(device_handle, buffer, nullptr);
  }
}

int VulkanExportableAllocation::exportHandle() {
  int fd = 0;

  VkMemoryGetFdInfoKHR vkMemoryGetFdInfoKHR = {};
  vkMemoryGetFdInfoKHR.sType = VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR;
  vkMemoryGetFdInfoKHR.pNext = NULL;
  vkMemoryGetFdInfoKHR.memory = handle_;
  vkMemoryGetFdInfoKHR.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT_KHR;

  VkResult vkres = fpGetMemoryFdKHR(device_, &vkMemoryGetFdInfoKHR, &fd);
  CHECK_VKRESULT(vkres, "Failed to export Vulkan memory handle.");

  return fd;
}
VulkanExportableAllocation::VulkanExportableAllocation(VkDevice device,
                                                       uint64_t size,
                                                       VkDeviceMemory handle)
    : VulkanAllocation(AllocationType::kExportable, device, size, handle) {}

VulkanMemoryMgr::~VulkanMemoryMgr() {
  freeAllAllocations();
}

VkResult VulkanMemoryMgr::alloc(const VkMemoryRequirements& requirements,
                                VkMemoryPropertyFlags properties,
                                bool enable_export,
                                VkDeviceMemory* mem_handle) {
  std::lock_guard<std::mutex> auto_lock(allocation_lock_);

#if TEST_MEMORY_BUDGET_EXT
  if (enable_export) {
    uint32_t heap_index = mem_properties_.memoryTypes[ext_mem_type_index_].heapIndex;
    auto const memory_budget = device_.getPhysicalDevice().queryMemoryBudgetProperties();
#if COUT_DEBUG
    std::cout << "  Heap budget: " << memory_budget.heapBudget[heap_index]
              << "  usage: " << memory_budget.heapUsage[heap_index] << std::endl;
#endif
  }
#endif

  /*
    RUNTIME_EX_ASSERT(total_allocation_count_ < max_allocation_count_,
                      "Unable to allocate device memory: Max allocation count reached!");
  */

  VkMemoryAllocateInfo alloc_info{};
  alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  alloc_info.allocationSize = requirements.size;
  alloc_info.memoryTypeIndex = findProperties(requirements.memoryTypeBits, properties);

  VkExportMemoryAllocateInfo export_info = {};
  if (enable_export) {
    export_info.sType = VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO;
    export_info.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
    alloc_info.pNext = &export_info;
  }

  CHECK_VKRESULT(vkAllocateMemory(device_.getHandle(), &alloc_info, nullptr, mem_handle),
                 "Error allocating device memory");

  allocation_map_.insert({*mem_handle, requirements.size});
  total_allocation_count_++;

  return VK_SUCCESS;
}

VulkanMemoryMgr::allocation_ptr VulkanMemoryMgr::alloc(
    const VkMemoryRequirements& requirements,
    VkMemoryPropertyFlags properties,
    bool enable_export) {
  VkDeviceMemory vk_mem;

  alloc(requirements, properties, enable_export, &vk_mem);

  if (enable_export) {
    return make_sinked_ptr<VulkanAllocation, VulkanExportableAllocation, VulkanMemoryMgr>(
        device_.getHandle(), requirements.size, vk_mem);
  } else {
    return make_sinked_ptr<VulkanAllocation, VulkanAllocation, VulkanMemoryMgr>(
        device_.getHandle(), requirements.size, vk_mem);
  }
}

void VulkanMemoryMgr::free(allocation_ptr allocation) {
  auto& deleter = allocation.get_deleter();
  CHECK(typeid(deleter) == typeid(SinkedDeleter<VulkanAllocation, VulkanMemoryMgr>));
  deleter.allow_delete_ = true;

  this->free(allocation->getHandle());
}

void VulkanMemoryMgr::free(VkDeviceMemory handle) {
  std::lock_guard<std::mutex> auto_lock(allocation_lock_);
  if (handle != VK_NULL_HANDLE) {
    auto it = allocation_map_.find(handle);
    if (it != allocation_map_.end()) {
      total_allocation_size_ -= it->second;
      total_allocation_count_--;
      vkFreeMemory(device_.getHandle(), handle, nullptr);
      allocation_map_.erase(handle);
    } else {
      THROW_RUNTIME_EX("Failed to find allocation block in allocation map");
    }
  } else {
    // TODO(scb): check/throw?
    LOG(WARNING) << "Unable to free untracked memory block, double free?";
  }
}

void VulkanMemoryMgr::freeAllAllocations() {
#if COUT_DEBUG
  std::cout << "freeing all vulkan allocations" << std::endl;
#endif
  std::lock_guard<std::mutex> auto_lock(allocation_lock_);
  if (allocation_map_.empty()) {
#if COUT_DEBUG
    std::cout << "allocation map is empty" << std::endl;
#endif
    return;
  }

  // We should never get here as owners of the allocated blocks should have already freed
  // them. If we get to this point something is likely leaking allocation blocks
  LOG(WARNING)
      << "Vulkan memory manager has outstanding allocations on shutdown for device "
      << device_.getGpuUUID();
  for (auto allocation : allocation_map_) {
    total_allocation_count_--;
    total_allocation_size_ -= allocation.second;
#if COUT_DEBUG
    std::cout << "Freeing " << allocation.second << " bytes" << std::endl;
#endif
    vkFreeMemory(device_.getHandle(), allocation.first, nullptr);
  }

  // TODO: verify counts and sizes are zero!
  allocation_map_.clear();
}

// Find a memory in `memoryTypeBitsRequirement` that includes all of `requiredProperties`
uint32_t VulkanMemoryMgr::findProperties(uint32_t mem_type_bits_requirement,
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

  CHECK(false) << "Failed to find suitable device memory type on device "
               << device_.getGpuUUID();
  return 0;
}

}  // namespace gfx
