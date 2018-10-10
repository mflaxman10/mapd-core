#include "PhysicalDevice.h"
#include "Device.h"
#include "Result.h"

#include "../../RenderError.h"

#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace GfxDriver {
namespace Vulkan {

PhysicalDevice::PhysicalDevice(const VkPhysicalDevice device, const VkSurfaceKHR surface)
    : _physicalDevice(device)
    , _bExtensionsEnumerated(false)
    , _bQueueFamiliesComplete(false)
    , _props{} {
  vkGetPhysicalDeviceProperties(device, &_props.base);
  _queryExtensionSupport();

  // Technically we only need to support the external memory extensions in the ICD,
  // but for safety check for 1.1 support, which pulls this all into core Vulkan,
  // including the basic properties2 method of querying advanced properties.
  bool is_vk_1_1 = (VK_VERSION_MAJOR(_props.base.apiVersion) > 1 ||
                    VK_VERSION_MINOR(_props.base.apiVersion) > 0);

  RUNTIME_EX_ASSERT(is_vk_1_1, "Vulkan version 1.1 or greater is required");

  // query general properties
  // 1.1 or VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME
  VkPhysicalDeviceProperties2 props2;

  props2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
  props2.pNext = &_props.id;

  // deviceUUID, driverUUID, and deviceLUID
  _props.id.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
  _props.id.pNext = &_props.extBuffer;

  // External object support
  // 1.1 or VK_KHR_EXTERNAL_MEMORY_CAPABILITIES_EXTENSION_NAME
  _props.extBuffer.sType = VK_STRUCTURE_TYPE_EXTERNAL_BUFFER_PROPERTIES;
  _props.extBuffer.pNext = &_props.extImageFormat;

  _props.extImageFormat.sType = VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES;
  _props.extImageFormat.pNext = &_props.extFence;

  // 1.1 or VK_KHR_EXTERNAL_FENCE_CAPABILITIES_EXTENSION_NAME
  _props.extFence.sType = VK_STRUCTURE_TYPE_EXTERNAL_FENCE_PROPERTIES;
  _props.extFence.pNext = &_props.extSemaphore;

  // 1.1 or VK_KHR_EXTERNAL_SEMAPHORE_CAPABILITIES_EXTENSION_NAME
  _props.extSemaphore.sType = VK_STRUCTURE_TYPE_EXTERNAL_SEMAPHORE_PROPERTIES;
  _props.extSemaphore.pNext = nullptr;

  // for max memory allocation size
  if (_supportsExtension(VK_KHR_MAINTENANCE3_EXTENSION_NAME)) {
    _props.extSemaphore.pNext = &_props.maintenance3;
    _props.maintenance3.sType =
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_3_PROPERTIES;
    _props.maintenance3.pNext = nullptr;
  }

  vkGetPhysicalDeviceProperties2(device, &props2);
  vkGetPhysicalDeviceFeatures(device, &_deviceFeatures);

  _findQueueFamilies(surface);
  if (surface != VK_NULL_HANDLE) {
    querySwapChainSupport(surface);
  }
}

bool PhysicalDevice::_supportsExtension(const std::string& extensionName) {
  if (!_bExtensionsEnumerated) {
    _queryExtensionSupport();
  }

  for (const auto& extension : _availableExtensions) {
    if (extension.extensionName == extensionName) {
      return true;
    }
  }
  return false;
}

bool PhysicalDevice::_supportsExtensions(const NameVector& requiredExtensions) {
  if (!_bExtensionsEnumerated) {
    _queryExtensionSupport();
  }

  std::set<std::string> missingExtensions(requiredExtensions.begin(),
                                          requiredExtensions.end());
  for (const auto& extension : _availableExtensions) {
    missingExtensions.erase(extension.extensionName);
  }
  return missingExtensions.empty();
}

bool PhysicalDevice::matchesUUID(const uint8_t* other) const {
  int ret = memcmp(&_props.id.deviceUUID, other, sizeof(VK_UUID_SIZE));
  if (ret == 0) {
    return true;
  }
  return false;
}

void PhysicalDevice::_queryExtensionSupport() {
  uint32_t extensionCount;
  CHECK_VKRESULT(vkEnumerateDeviceExtensionProperties(
                     _physicalDevice, nullptr, &extensionCount, nullptr),
                 "Error enumerating device extension properties");

  _availableExtensions.resize(extensionCount);
  CHECK_VKRESULT(
      vkEnumerateDeviceExtensionProperties(
          _physicalDevice, nullptr, &extensionCount, _availableExtensions.data()),
      "Error enumerating device extension properties");

  _bExtensionsEnumerated = true;
}

void PhysicalDevice::_findQueueFamilies(VkSurfaceKHR surface) {
  uint32_t queue_family_count = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(_physicalDevice, &queue_family_count, nullptr);

  _queueFamilyProps.resize(queue_family_count);
  vkGetPhysicalDeviceQueueFamilyProperties(
      _physicalDevice, &queue_family_count, _queueFamilyProps.data());

  _bQueueFamiliesComplete = false;

  int i = 0;
  for (const auto& queue_family : _queueFamilyProps) {
    // For now we just want a unified queue with support for
    // graphics and compute, plus presentation when rendering to a window.
    // Also look for a dedicated transfer queue family to allow queue
    // syncing development (graphics and compute implicitly support transfer)
    if (queue_family.queueCount > 0) {
      if (!_bQueueFamiliesComplete &&
          (queue_family.queueFlags & VK_QUEUE_GRAPHICS_BIT) == VK_QUEUE_GRAPHICS_BIT) {
        if ((queue_family.queueFlags & VK_QUEUE_COMPUTE_BIT) == VK_QUEUE_COMPUTE_BIT) {
          VkBool32 present_supported = false;
          if (surface != VK_NULL_HANDLE) {
            vkGetPhysicalDeviceSurfaceSupportKHR(
                _physicalDevice, i, surface, &present_supported);
          }
          if ((surface == VK_NULL_HANDLE) || present_supported) {
            _queueFamilyIndices.graphics = i;
            _queueFamilyIndices.compute = i;
            _queueFamilyIndices.present = i;

            _bQueueFamiliesComplete = true;
          }
        }
      } else if ((queue_family.queueFlags & VK_QUEUE_TRANSFER_BIT) ==
                 VK_QUEUE_TRANSFER_BIT) {
        _queueFamilyIndices.transfer = i;
      }
    }
    i++;
  }
}

bool PhysicalDevice::_supportsQueueFamilies() const {
  return _bQueueFamiliesComplete;
}

void PhysicalDevice::querySwapChainSupport(const VkSurfaceKHR surface) {
  CHECK_VKRESULT(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(
                     _physicalDevice, surface, &_swapChainDetails.capabilities),
                 "Error getting surface capabilities from device.");

  uint32_t formatCount;
  CHECK_VKRESULT(vkGetPhysicalDeviceSurfaceFormatsKHR(
                     _physicalDevice, surface, &formatCount, nullptr),
                 "Error getting surface format count from device.");

  if (formatCount != 0) {
    _swapChainDetails.formats.resize(formatCount);
    CHECK_VKRESULT(
        vkGetPhysicalDeviceSurfaceFormatsKHR(
            _physicalDevice, surface, &formatCount, _swapChainDetails.formats.data()),
        "Error getting surface formats from device.");
  }

  uint32_t presentModeCount;
  CHECK_VKRESULT(vkGetPhysicalDeviceSurfacePresentModesKHR(
                     _physicalDevice, surface, &presentModeCount, nullptr),
                 "Error getting present mode count from device.");

  if (presentModeCount != 0) {
    _swapChainDetails.presentModes.resize(presentModeCount);
    CHECK_VKRESULT(
        vkGetPhysicalDeviceSurfacePresentModesKHR(_physicalDevice,
                                                  surface,
                                                  &presentModeCount,
                                                  _swapChainDetails.presentModes.data()),
        "Error getting present modes from device.");
  }
}

VkFormatProperties PhysicalDevice::_getFormatProperties(VkFormat format) const {
  VkFormatProperties props;
  vkGetPhysicalDeviceFormatProperties(_physicalDevice, format, &props);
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
  logExtMemoryHandleTypeBits(_props.extBuffer.handleType);
}
*/
static std::vector<std::string> dvcTypeToString = {"Other",
                                                   "Integrated GPU",
                                                   "Discrete GPU",
                                                   "Virtual GPU",
                                                   "CPU"};

#define VENDOR_ID_AMD 0x1002
#define VENDOR_ID_NVIDIA 0x10DE
#define VENDOR_ID_INTEL 0x8086

void PhysicalDevice::logInfo(bool logQueueFamilies, bool logMemoryProps) const {
  VLOG(1) << "Found Vulkan device: " << _props.base.deviceName;
  VLOG(1) << " Type: " << dvcTypeToString[_props.base.deviceType].c_str();

  VLOG(1) << " API version: " << VK_VERSION_MAJOR(_props.base.apiVersion) << "."
          << VK_VERSION_MINOR(_props.base.apiVersion) << "."
          << VK_VERSION_PATCH(_props.base.apiVersion);

  if (_props.base.vendorID == VENDOR_ID_NVIDIA) {
    VLOG(1) << " Vendor: NVidia";
    uint32_t ver = _props.base.driverVersion;
    // Unpack NVidia driver version
    VLOG(1) << " Driver Version: " << ((ver >> 22) & 0x3ff) << "."
            << ((ver >> 14) & 0x0ff) << "." << ((ver >> 6) & 0x0ff);
  } else if (_props.base.vendorID == VENDOR_ID_INTEL) {
    VLOG(1) << " Vendor: Intel";
    VLOG(1) << " Driver Version: " << _props.base.driverVersion;
  } else if (_props.base.vendorID == VENDOR_ID_AMD) {
    VLOG(1) << " Vendor: AMD";
    VLOG(1) << " Driver Version: " << _props.base.driverVersion;
  } else {
    VLOG(1) << " Vendor: " << _props.base.vendorID;
    VLOG(1) << " Driver Version: " << _props.base.driverVersion;
  }

  if (logQueueFamilies) {
    logQueueFamilyProperties(_queueFamilyProps);
  }
  if (logMemoryProps) {
    VkPhysicalDeviceMemoryProperties mem_props;
    vkGetPhysicalDeviceMemoryProperties(_physicalDevice, &mem_props);
    logMemoryHeapProperties(mem_props);
    // logExternalMemoryProperties();
  }
}

}  // namespace Vulkan

}  // namespace GfxDriver