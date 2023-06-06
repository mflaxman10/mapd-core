#include "GfxDriver/Drivers/Vulkan/VulkanMemoryMgr.h"

#include <fcntl.h>

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanPlatformUtils.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
#include "GfxDriver/RenderError.h"
#include "GfxDriver/Resources/ResourceManager.h"

#define COUT_DEBUG 0
#if COUT_DEBUG
#include <iostream>
#endif

namespace gfx {

VulkanAllocation::VulkanAllocation(const VulkanDeviceContext& device_ctx,
                                   uint64_t size,
                                   VkDeviceMemory handle)
    : VulkanAllocation(AllocationType::kGeneric, device_ctx, size, handle) {}

VulkanAllocation::VulkanAllocation(AllocationType alloc_type,
                                   const VulkanDeviceContext& device_ctx,
                                   uint64_t size,
                                   VkDeviceMemory handle)
    : alloc_type_{alloc_type}, device_ctx_{device_ctx}, size_{size}, handle_{handle} {}

uint64_t VulkanAllocation::size() {
  return size_;
}

int VulkanExportableAllocation::exportHandle() {
  int fd = 0;

  VkMemoryGetFdInfoKHR vkMemoryGetFdInfoKHR = {};
  vkMemoryGetFdInfoKHR.sType = VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR;
  vkMemoryGetFdInfoKHR.pNext = NULL;
  vkMemoryGetFdInfoKHR.memory = handle_;
  vkMemoryGetFdInfoKHR.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT_KHR;

  auto vkres = device_ctx_.getFunctions().vkGetMemoryFdKHR(
      device_ctx_.getHandle(), &vkMemoryGetFdInfoKHR, &fd);
  CHECK_VKRESULT(vkres, "Failed to export Vulkan memory handle.");

  return fd;
}

VulkanExportableAllocation::VulkanExportableAllocation(
    const VulkanDeviceContext& device_ctx,
    uint64_t size,
    VkDeviceMemory handle)
    : VulkanAllocation(AllocationType::kExportable, device_ctx, size, handle) {}

VulkanImportedAllocation::VulkanImportedAllocation(const VulkanDeviceContext& device_ctx,
                                                   uint64_t size,
                                                   VkDeviceMemory handle)
    : VulkanAllocation(AllocationType::kImported, device_ctx, size, handle) {}

VulkanMemoryMgr::VulkanMemoryMgr(const VulkanDeviceContext& device)
    : device_{device}
    , mem_properties_{}
    , total_allocated_{0ul}
    , peak_total_allocated_{0ul}
    , total_imported_{0ul}
    , peak_total_imported_{0ul}
    , ext_mem_type_index_{0} {
  vkGetPhysicalDeviceMemoryProperties(device_.getPhysicalDevice().getHandle(),
                                      &mem_properties_);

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

VulkanMemoryMgr::~VulkanMemoryMgr() {
  freeAllAllocations();
}

VulkanMemoryMgr::allocation_ptr VulkanMemoryMgr::alloc(
    std::string_view resource_name,
    const VkMemoryRequirements& requirements,
    VkMemoryPropertyFlags properties,
    bool enable_export,
    bool enable_device_address,
    int32_t import_allocation_fd,
    std::optional<LoggingCallback> logging_callback,
    logger::Severity oom_log_level) {
  std::lock_guard<std::mutex> auto_lock(allocation_lock_);

  CHECK(!(enable_export && import_allocation_fd >= 0))
      << "Export and Import are mutually-exclusive";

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
    RUNTIME_EX_ASSERT(allocation_map_.size() < max_allocation_count_,
                      "Unable to allocate device memory: Max allocation count reached!");
  */

  VkMemoryAllocateInfo alloc_info = {};
  VkStructChainBuilder alloc_info_chain(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                        &alloc_info);
  alloc_info.allocationSize = requirements.size;
  alloc_info.memoryTypeIndex = findProperties(requirements.memoryTypeBits, properties);

  VkMemoryAllocateFlagsInfo flags_info = {};
  if (enable_device_address) {
    flags_info.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    alloc_info_chain.add(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, &flags_info);
  }

  VkExportMemoryAllocateInfo export_info = {};
  VkImportMemoryFdInfoKHR import_info = {};
  if (enable_export) {
    export_info.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
    alloc_info_chain.add(VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, &export_info);
  } else if (import_allocation_fd >= 0) {
    import_info.fd = import_allocation_fd;
    import_info.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
    alloc_info_chain.add(VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, &import_info);
  }

  VkDeviceMemory mem_handle;
  auto result = vkAllocateMemory(device_.getHandle(), &alloc_info, nullptr, &mem_handle);
  if (result != VK_SUCCESS) {
    if ((result == VK_ERROR_OUT_OF_DEVICE_MEMORY) &&
        logger::fast_logging_check(oom_log_level)) {
      std::stringstream log_ss;
      log_ss << "Out of device memory error allocating " << requirements.size
             << " bytes on GPU " << device_.getGpuId();
      log_ss << "\nResource: \"" << resource_name << "\"";
      log_ss << "\n\n";
      device_.logMemoryBudgetInfo(log_ss);
      log_ss << "\n";
      device_.getResourceManager().logMemorySummary(log_ss);
      if (logging_callback) {
        log_ss << "\n";
        (*logging_callback)(log_ss);
      }
      SLOG(oom_log_level) << log_ss.str();
    }
    std::stringstream exception_ss;
    exception_ss << "Error allocating " << requirements.size << " bytes on GPU "
                 << device_.getGpuId();
    CHECK_VKRESULT(result, exception_ss.str());
  }

  std::unique_ptr<VulkanAllocation> allocation;
  if (enable_export) {
    allocation = std::make_unique<VulkanExportableAllocation>(
        device_, requirements.size, mem_handle);
  } else if (import_allocation_fd >= 0) {
    allocation = std::make_unique<VulkanImportedAllocation>(
        device_, requirements.size, mem_handle);
  } else {
    allocation =
        std::make_unique<VulkanAllocation>(device_, requirements.size, mem_handle);
  }

  auto [itr, inserted] = allocation_map_.try_emplace(mem_handle, std::move(allocation));

  CHECK(inserted) << device_.getGpuId() << ':' << "0x" << std::hex << mem_handle << ":"
                  << std::dec << requirements.size;

  if (import_allocation_fd >= 0) {
    total_imported_ += itr->second->size();
    if (total_imported_ > peak_total_imported_) {
      peak_total_imported_ = total_imported_;
    }
  } else {
    total_allocated_ += itr->second->size();
    if (total_allocated_ > peak_total_allocated_) {
      peak_total_allocated_ = total_allocated_;
    }
  }

  // The sinked ptr is what we hand out to callers. It does not own the allocation.
  return make_sinked_ptr<VulkanAllocation, VulkanMemoryMgr>(itr->second.get());
}

void VulkanMemoryMgr::free(allocation_ptr allocation) {
  std::lock_guard<std::mutex> auto_lock(allocation_lock_);

  auto& deleter = allocation.get_deleter();
  CHECK(typeid(deleter) == typeid(SinkedDeleter<VulkanAllocation, VulkanMemoryMgr>));
  deleter.allow_delete_ = true;

  auto handle = allocation->getHandle();
  allocation.reset();

  if (handle != VK_NULL_HANDLE) {
    auto it = allocation_map_.find(handle);
    if (it != allocation_map_.end()) {
      vkFreeMemory(device_.getHandle(), handle, nullptr);
      if (it->second->getAllocationType() ==
          VulkanAllocation::AllocationType::kImported) {
        total_imported_ -= it->second->size();
      } else {
        total_allocated_ -= it->second->size();
      }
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
  for (auto& allocation : allocation_map_) {
#if COUT_DEBUG
    std::cout << "Freeing " << allocation.second->size() << " bytes" << std::endl;
#endif
    vkFreeMemory(device_.getHandle(), allocation.first, nullptr);
  }
  total_allocated_ = 0ul;
  total_imported_ = 0ul;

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

uint64_t VulkanMemoryMgr::getPeakMemoryUsage() const {
  return peak_total_allocated_;
}

}  // namespace gfx
