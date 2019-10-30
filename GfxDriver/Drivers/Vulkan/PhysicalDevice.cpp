#include "GfxDriver/Drivers/Vulkan/PhysicalDevice.h"

#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "GfxDriver/Drivers/Vulkan/Device.h"
#include "GfxDriver/Drivers/Vulkan/Result.h"
#include "GfxDriver/RenderError.h"

namespace GfxDriver {
namespace Vulkan {

PhysicalDevice::PhysicalDevice(const VkPhysicalDevice device)
    : vk_physical_device_(device)
    , are_extensions_enumerated_(false)
    , are_queue_families_complete_(false)
    , properties_{} {
  vkGetPhysicalDeviceProperties(device, &properties_.base);
  queryExtensionSupport();

  // Technically we only need to support the external memory extensions in the ICD,
  // but for safety check for 1.1 support, which pulls this all into core Vulkan,
  // including the basic properties2 method of querying advanced properties.
  bool is_vk_1_1 = (VK_VERSION_MAJOR(properties_.base.apiVersion) > 1 ||
                    VK_VERSION_MINOR(properties_.base.apiVersion) > 0);

  RUNTIME_EX_ASSERT(is_vk_1_1, "Vulkan version 1.1 or greater is required");

  // query general properties
  // 1.1 or VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME
  VkPhysicalDeviceProperties2 props2;

  props2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
  VkPhysicalDeviceIDProperties id_props = {};
  props2.pNext = &id_props;

  // deviceUUID, driverUUID, and deviceLUID
  id_props.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
  id_props.pNext = &properties_.external_buffer;

  // External object support
  // 1.1 or VK_KHR_EXTERNAL_MEMORY_CAPABILITIES_EXTENSION_NAME
  properties_.external_buffer.sType = VK_STRUCTURE_TYPE_EXTERNAL_BUFFER_PROPERTIES;
  properties_.external_buffer.pNext = &properties_.external_image_format;

  properties_.external_image_format.sType =
      VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES;
  properties_.external_image_format.pNext = &properties_.external_fence;

  // 1.1 or VK_KHR_EXTERNAL_FENCE_CAPABILITIES_EXTENSION_NAME
  properties_.external_fence.sType = VK_STRUCTURE_TYPE_EXTERNAL_FENCE_PROPERTIES;
  properties_.external_fence.pNext = &properties_.external_semaphore;

  // 1.1 or VK_KHR_EXTERNAL_SEMAPHORE_CAPABILITIES_EXTENSION_NAME
  properties_.external_semaphore.sType = VK_STRUCTURE_TYPE_EXTERNAL_SEMAPHORE_PROPERTIES;
  properties_.external_semaphore.pNext = &properties_.shader_atomic_int64;

  // VK_KHR_SHADER_ATOMIC_INT64_EXTENSION_NAME
  properties_.shader_atomic_int64.sType =
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_INT64_FEATURES_KHR;
  properties_.shader_atomic_int64.pNext = nullptr;

  // for max memory allocation size
  if (supportsExtension(VK_KHR_MAINTENANCE3_EXTENSION_NAME)) {
    properties_.external_semaphore.pNext = &properties_.maintenance3;
    properties_.maintenance3.sType =
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_3_PROPERTIES;
    properties_.maintenance3.pNext = nullptr;
  }

  vkGetPhysicalDeviceProperties2(device, &props2);
  uuid_ = omnisci::UUID(id_props.deviceUUID);
  vkGetPhysicalDeviceFeatures(device, &device_features_);

  findQueueFamilies();
}

bool PhysicalDevice::supportsExtension(const std::string& extension_name) {
  if (!are_extensions_enumerated_) {
    queryExtensionSupport();
  }

  for (const auto& extension : available_extensions_) {
    if (extension.extensionName == extension_name) {
      return true;
    }
  }
  return false;
}

bool PhysicalDevice::supportsExtensions(const NameVector& required_extensions) {
  if (!are_extensions_enumerated_) {
    queryExtensionSupport();
  }

  std::set<std::string> missing_extensions(required_extensions.begin(),
                                           required_extensions.end());
  for (const auto& extension : available_extensions_) {
    missing_extensions.erase(extension.extensionName);
  }
  return missing_extensions.empty();
}

void PhysicalDevice::queryExtensionSupport() {
  uint32_t extension_count;
  CHECK_VKRESULT(vkEnumerateDeviceExtensionProperties(
                     vk_physical_device_, nullptr, &extension_count, nullptr),
                 "Error enumerating device extension properties");

  available_extensions_.resize(extension_count);
  CHECK_VKRESULT(
      vkEnumerateDeviceExtensionProperties(
          vk_physical_device_, nullptr, &extension_count, available_extensions_.data()),
      "Error enumerating device extension properties");

  are_extensions_enumerated_ = true;
}

void PhysicalDevice::findQueueFamilies() {
  uint32_t queue_family_count = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(
      vk_physical_device_, &queue_family_count, nullptr);

  queue_family_props_.resize(queue_family_count);
  vkGetPhysicalDeviceQueueFamilyProperties(
      vk_physical_device_, &queue_family_count, queue_family_props_.data());

  are_queue_families_complete_ = false;

  int i = 0;
  for (const auto& queue_family : queue_family_props_) {
    // For now we just want a unified queue with support for
    // graphics and compute, plus presentation when rendering to a window.
    // Also look for a dedicated transfer queue family to allow queue
    // syncing development (graphics and compute implicitly support transfer)
    if (queue_family.queueCount > 0) {
      if (!are_queue_families_complete_ &&
          (queue_family.queueFlags & VK_QUEUE_GRAPHICS_BIT) == VK_QUEUE_GRAPHICS_BIT) {
        if ((queue_family.queueFlags & VK_QUEUE_COMPUTE_BIT) == VK_QUEUE_COMPUTE_BIT) {
          queue_family_indices_.graphics = i;
          queue_family_indices_.compute = i;

          are_queue_families_complete_ = true;
        }
      } else if ((queue_family.queueFlags & VK_QUEUE_TRANSFER_BIT) ==
                 VK_QUEUE_TRANSFER_BIT) {
        queue_family_indices_.transfer = i;
      }
    }
    i++;
  }
}

bool PhysicalDevice::supportsQueueFamilies() const {
  return are_queue_families_complete_;
}

VkFormatProperties PhysicalDevice::getFormatProperties(VkFormat format) const {
  VkFormatProperties props;
  vkGetPhysicalDeviceFormatProperties(vk_physical_device_, format, &props);
  return props;
}

static void logQueueFamilyProperties(const std::vector<VkQueueFamilyProperties>& props) {
  size_t num_families = props.size();
  VLOG(1) << " Found " << num_families << " queue families:";
  for (size_t i = 0; i < num_families; ++i) {
    std::ostringstream logmsg;
    const VkQueueFamilyProperties& p = props[i];
    logmsg << "  family: " << i;
    logmsg << "  queues: " << p.queueCount;
    if (p.queueCount < 10)
      logmsg << " ";
    logmsg << "  timestamp bits: " << p.timestampValidBits;
    logmsg << "  types: ";
    if ((p.queueFlags & VK_QUEUE_GRAPHICS_BIT) == VK_QUEUE_GRAPHICS_BIT)
      logmsg << "[Gfx]";
    if ((p.queueFlags & VK_QUEUE_COMPUTE_BIT) == VK_QUEUE_COMPUTE_BIT)
      logmsg << "[Cmp]";
    if ((p.queueFlags & VK_QUEUE_TRANSFER_BIT) == VK_QUEUE_TRANSFER_BIT)
      logmsg << "[Xfr]";
    if ((p.queueFlags & VK_QUEUE_SPARSE_BINDING_BIT) == VK_QUEUE_SPARSE_BINDING_BIT)
      logmsg << "[SpB]";

    VLOG(1) << logmsg.str();
  }
}

static void logMemoryHeapProperties(const VkPhysicalDeviceMemoryProperties& mem_props) {
  VLOG(1) << " Memory heap properties:";
  VLOG(1) << "  # types: " << mem_props.memoryTypeCount;
  VLOG(1) << "  # heaps: " << mem_props.memoryHeapCount;
  for (uint32_t i = 0; i < mem_props.memoryTypeCount; i++) {
    std::stringstream logmsg;
    uint32_t heap_index = mem_props.memoryTypes[i].heapIndex;
    VkMemoryPropertyFlags flags = mem_props.memoryTypes[i].propertyFlags;
    logmsg << "    heap " << heap_index
           << ": size: " << mem_props.memoryHeaps[heap_index].size << " flags: ";
    if ((flags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) ==
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) {
      logmsg << "[DvcLocal]";
    }
    if ((flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) ==
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) {
      logmsg << "[HostVis]";
    }
    if ((flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) ==
        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) {
      logmsg << "[HostCoherent]";
    }
    if ((flags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT) ==
        VK_MEMORY_PROPERTY_HOST_CACHED_BIT) {
      logmsg << "[HostCached]";
    }
    if ((flags & VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT) ==
        VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT) {
      logmsg << "[LazyAlloc]";
    }
    VLOG(1) << logmsg.str();
  }
}
/*
static void logExtMemoryHandleTypeBits(const VkExternalMemoryHandleTypeFlagBits& bits) {
  if ((VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT & bits) ==
      VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT)
    VLOG(1) << "  VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT";
  if ((VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT & bits) ==
      VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT)
    VLOG(1) << "  VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT";
  if ((VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_KMT_BIT & bits) ==
      VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_KMT_BIT)
    VLOG(1) << "  VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_KMT_BIT";
  if ((VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT & bits) ==
      VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT)
    VLOG(1) << "  VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT";
  if ((VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_KMT_BIT & bits) ==
      VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_KMT_BIT)
    VLOG(1) << "  VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_KMT_BIT";
  if ((VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_HEAP_BIT & bits) ==
      VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_HEAP_BIT)
    VLOG(1) << "  VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_HEAP_BIT";
  if ((VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT & bits) ==
      VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT)
    VLOG(1) << "  VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT";
  // 	if ((VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID & bits) ==
  // VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID) VLOG(1)
  // << " VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID " ;
  if ((VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT & bits) ==
      VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT)
    VLOG(1) << "  VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT";
  if ((VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_MAPPED_FOREIGN_MEMORY_BIT_EXT & bits) ==
      VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_MAPPED_FOREIGN_MEMORY_BIT_EXT)
    VLOG(1) << "  VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_MAPPED_FOREIGN_MEMORY_BIT_EXT";
}

static void logExternalMemoryProperties() {
  VLOG(1) << "External Memory Capabilities:";
  VLOG(1) << "  Buffer Handle Types:";
  logExtMemoryHandleTypeBits(properties_.extBuffer.handleType);
}
*/
static std::vector<std::string> g_device_type_to_string = {"Other",
                                                           "Integrated GPU",
                                                           "Discrete GPU",
                                                           "Virtual GPU",
                                                           "CPU"};

#define VENDOR_ID_AMD 0x1002
#define VENDOR_ID_NVIDIA 0x10DE
#define VENDOR_ID_INTEL 0x8086

void PhysicalDevice::logInfo(bool do_log_queue_families, bool do_log_memory_props) const {
  VLOG(1) << "Found Vulkan device: " << properties_.base.deviceName;
  VLOG(1) << " Type: " << g_device_type_to_string[properties_.base.deviceType].c_str();

  VLOG(1) << " API version: " << VK_VERSION_MAJOR(properties_.base.apiVersion) << "."
          << VK_VERSION_MINOR(properties_.base.apiVersion) << "."
          << VK_VERSION_PATCH(properties_.base.apiVersion);

  if (properties_.base.vendorID == VENDOR_ID_NVIDIA) {
    VLOG(1) << " Vendor: NVidia";
    uint32_t ver = properties_.base.driverVersion;
    // Unpack NVidia driver version
    VLOG(1) << " Driver Version: " << ((ver >> 22) & 0x3ff) << "."
            << ((ver >> 14) & 0x0ff) << "." << ((ver >> 6) & 0x0ff);
  } else if (properties_.base.vendorID == VENDOR_ID_INTEL) {
    VLOG(1) << " Vendor: Intel";
    VLOG(1) << " Driver Version: " << properties_.base.driverVersion;
  } else if (properties_.base.vendorID == VENDOR_ID_AMD) {
    VLOG(1) << " Vendor: AMD";
    VLOG(1) << " Driver Version: " << properties_.base.driverVersion;
  } else {
    VLOG(1) << " Vendor: " << properties_.base.vendorID;
    VLOG(1) << " Driver Version: " << properties_.base.driverVersion;
  }

  if (do_log_queue_families) {
    logQueueFamilyProperties(queue_family_props_);
  }
  if (do_log_memory_props) {
    VkPhysicalDeviceMemoryProperties mem_props;
    vkGetPhysicalDeviceMemoryProperties(vk_physical_device_, &mem_props);
    logMemoryHeapProperties(mem_props);
    // logExternalMemoryProperties();
  }
}

}  // namespace Vulkan
}  // namespace GfxDriver
