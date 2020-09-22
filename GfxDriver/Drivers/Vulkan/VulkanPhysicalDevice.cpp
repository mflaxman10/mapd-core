#include "GfxDriver/Drivers/Vulkan/VulkanPhysicalDevice.h"

#include <set>
#include <string>
#include <vector>

#include "GfxDriver/Drivers/Vulkan/VulkanPlatformUtils.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
#include "GfxDriver/RenderError.h"

namespace gfx {

namespace {

// this must align with the VkPhyicalDeviceType enum:
// https://www.khronos.org/registry/vulkan/specs/1.2-extensions/man/html/VkPhysicalDeviceType.html
static std::array<std::string_view, 5> g_device_type_to_string = {"Other",
                                                                  "Integrated GPU",
                                                                  "Discrete GPU",
                                                                  "Virtual GPU",
                                                                  "CPU"};

#define VENDOR_ID_AMD 0x1002
#define VENDOR_ID_NVIDIA 0x10DE
#define VENDOR_ID_INTEL 0x8086

}  // namespace

VulkanPhysicalDevice::VulkanPhysicalDevice(const VkPhysicalDevice device)
    : vk_physical_device_(device)
    , are_extensions_enumerated_(false)
    , device_features_{}
    , properties_{} {
  vkGetPhysicalDeviceProperties(device, &properties_.base);
  queryExtensionSupport();

  // Technically we only need to support the external memory extensions in the ICD,
  // but for safety check for 1.1 support, which pulls this all into core Vulkan,
  // including the basic properties2 method of querying advanced properties.
  bool is_vk_1_1 = (VK_VERSION_MAJOR(properties_.base.apiVersion) > 1 ||
                    VK_VERSION_MINOR(properties_.base.apiVersion) > 0);

  RUNTIME_EX_ASSERT(is_vk_1_1, "Vulkan version 1.1 or greater is required");

  // extract the vendor
  switch (properties_.base.vendorID) {
    case VENDOR_ID_NVIDIA:
      properties_.vendor = DeviceVendor::kNvidia;
      break;
    case VENDOR_ID_INTEL:
      properties_.vendor = DeviceVendor::kIntel;
      break;
    case VENDOR_ID_AMD:
      properties_.vendor = DeviceVendor::kAMD;
      break;
    default:
      properties_.vendor = DeviceVendor::kOther;
      break;
  }

  // Vulkan 1.1 Core

  // General properties
  VkPhysicalDeviceProperties2 props2;
  VkStructChainBuilder chain(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &props2);

  // deviceUUID, driverUUID, and deviceLUID (LUID is Windows only)
  chain.add(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES, &properties_.id_props);

  // External memory support
  // NOTE: Vulkan 1.1 core added vkGetPhysicalDeviceExternal*Properties functions to query
  // these directly as well
  chain.add(VK_STRUCTURE_TYPE_EXTERNAL_BUFFER_PROPERTIES, &properties_.external_buffer);
  chain.add(VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES,
            &properties_.external_image_format);
  chain.add(VK_STRUCTURE_TYPE_EXTERNAL_FENCE_PROPERTIES, &properties_.external_fence);
  chain.add(VK_STRUCTURE_TYPE_EXTERNAL_SEMAPHORE_PROPERTIES,
            &properties_.external_semaphore);

  // Max memory allocation size
  if (supportsExtension(VK_KHR_MAINTENANCE3_EXTENSION_NAME)) {
    chain.add(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_3_PROPERTIES,
              &properties_.maintenance3);
  }

  // Vulkan 1.1 extensions (1.2 core)

  // Shader atomic int64
  chain.add(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_INT64_FEATURES_KHR,
            &properties_.shader_atomic_int64);

  // Driver information
  if (supportsExtension(VK_KHR_DRIVER_PROPERTIES_EXTENSION_NAME)) {
    chain.add(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES_KHR,
              &properties_.driver_properties);
  }

  // Get everything
  vkGetPhysicalDeviceProperties2(device, &props2);
  uuid_ = omnisci::UUID(properties_.id_props.deviceUUID);
  driver_uuid_ = omnisci::UUID(properties_.id_props.driverUUID);

  vkGetPhysicalDeviceFeatures(device, &device_features_);
  findQueueFamilies();
}

VkPhysicalDeviceMemoryBudgetPropertiesEXT VulkanPhysicalDevice::queryMemoryBudget() {
  VkPhysicalDeviceMemoryBudgetPropertiesEXT mem_budget{};
  if (supportsExtension(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME)) {
    VkPhysicalDeviceProperties2 props2{};
    props2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;

    mem_budget.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT;
    mem_budget.pNext = nullptr;
    props2.pNext = &mem_budget;

    vkGetPhysicalDeviceProperties2(vk_physical_device_, &props2);
  }
  return mem_budget;
}

bool VulkanPhysicalDevice::supportsExtension(const std::string& extension_name) {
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

bool VulkanPhysicalDevice::supportsExtensions(const CStrVector& required_extensions) {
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

void VulkanPhysicalDevice::queryExtensionSupport() {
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

void VulkanPhysicalDevice::findQueueFamilies() {
  uint32_t queue_family_count = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(
      vk_physical_device_, &queue_family_count, nullptr);

  queue_family_props_.resize(queue_family_count);
  vkGetPhysicalDeviceQueueFamilyProperties(
      vk_physical_device_, &queue_family_count, queue_family_props_.data());

  int i = 0;
  for (const auto& queue_family : queue_family_props_) {
    if (queue_family.queueCount > 0) {
      if ((queue_family.queueFlags & VK_QUEUE_GRAPHICS_BIT) &&
          (queue_family.queueFlags & VK_QUEUE_COMPUTE_BIT) &&
          (queue_family.queueFlags & VK_QUEUE_TRANSFER_BIT)) {
        // Found conformant graphics queue
        queue_family_indices_.graphics = i;
      } else if (queue_family.queueFlags & VK_QUEUE_COMPUTE_BIT) {
        // Found dedicated compute queue
        queue_family_indices_.compute = i;
      } else if (queue_family.queueFlags & VK_QUEUE_TRANSFER_BIT) {
        // Found dedicated transfer queues
        queue_family_indices_.transfer = i;
      }
    }
    i++;
  }
}

VkFormatProperties VulkanPhysicalDevice::getFormatProperties(VkFormat format) const {
  VkFormatProperties props;
  vkGetPhysicalDeviceFormatProperties(vk_physical_device_, format, &props);
  return props;
}

static void logQueueFamilyProperties(std::stringstream& stream,
                                     const std::vector<VkQueueFamilyProperties>& props) {
  size_t num_families = props.size();
  stream << "Vulkan queue families:" << '\n';
  for (size_t i = 0; i < num_families; ++i) {
    const VkQueueFamilyProperties& p = props[i];
    stream << "  family: " << i;
    stream << "  queues: " << p.queueCount;
    if (p.queueCount < 10) {
      stream << " ";
    }
    stream << "  timestamp bits: " << p.timestampValidBits;
    stream << "  types: ";
    if ((p.queueFlags & VK_QUEUE_GRAPHICS_BIT) == VK_QUEUE_GRAPHICS_BIT) {
      stream << "[Gfx]";
    }
    if ((p.queueFlags & VK_QUEUE_COMPUTE_BIT) == VK_QUEUE_COMPUTE_BIT) {
      stream << "[Cmp]";
    }
    if ((p.queueFlags & VK_QUEUE_TRANSFER_BIT) == VK_QUEUE_TRANSFER_BIT) {
      stream << "[Xfr]";
    }
    if ((p.queueFlags & VK_QUEUE_SPARSE_BINDING_BIT) == VK_QUEUE_SPARSE_BINDING_BIT) {
      stream << "[SpB]";
    }
    stream << '\n';
  }
}

static void logMemoryHeapProperties(std::stringstream& stream,
                                    const VkPhysicalDeviceMemoryProperties& mem_props) {
  stream << "Vulkan memory heap properties:\n";
  int num_usable_types = 0;
  for (uint32_t i = 0; i < mem_props.memoryTypeCount; i++) {
    if (mem_props.memoryTypes[i].propertyFlags) {
      num_usable_types++;
    }
  }
  stream << "  # types: " << mem_props.memoryTypeCount << " (" << num_usable_types
         << " usable)\n";
  stream << "  # heaps: " << mem_props.memoryHeapCount << '\n';
  for (uint32_t i = 0; i < mem_props.memoryTypeCount; i++) {
    uint32_t heap_index = mem_props.memoryTypes[i].heapIndex;
    VkMemoryPropertyFlags flags = mem_props.memoryTypes[i].propertyFlags;
    if (flags) {
      stream << "    heap " << heap_index
             << ": size: " << mem_props.memoryHeaps[heap_index].size << " flags: ";
      if ((flags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) ==
          VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) {
        stream << "[DvcLocal]";
      }
      if ((flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) ==
          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) {
        stream << "[HostVis]";
      }
      if ((flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) ==
          VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) {
        stream << "[HostCoherent]";
      }
      if ((flags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT) ==
          VK_MEMORY_PROPERTY_HOST_CACHED_BIT) {
        stream << "[HostCached]";
      }
      if ((flags & VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT) ==
          VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT) {
        stream << "[LazyAlloc]";
      }
      stream << '\n';
    }
  }
}

std::stringstream VulkanPhysicalDevice::buildLog(bool do_log_queue_families,
                                                 bool do_log_memory_props) const {
  std::stringstream stream;
  {
    // Base properties
    {
      auto const& p = properties_.base;
      stream << "Vulkan device properties:\n";
      stream << " Name: " << p.deviceName << '\n';
      stream << " Type: " << g_device_type_to_string[p.deviceType] << '\n';
      stream << " Vulkan API version: " << vulkan_version_to_string(p.apiVersion) << '\n';
    }

    // Driver properties
    // Use the driver properties extension if available, otherwise use the less
    // descriptive base properties
    if (properties_.driver_properties.sType ==
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES_KHR) {
      auto const& p = properties_.driver_properties;
      stream << "Vulkan device driver Properties:" << '\n';
      stream << " Id: " << vk_driver_id_to_string(p.driverID) << '\n';
      stream << " Name: " << std::string(p.driverName) << '\n';
      stream << " Info: " << std::string(p.driverInfo) << '\n';
      auto const& v = p.conformanceVersion;
      stream << " Conformance Version: " << +v.major << "." << +v.minor << "."
             << +v.subminor << "." << +v.patch << '\n';
    } else {
      auto const& p = properties_.base;
      switch (getVendor()) {
        case DeviceVendor::kNvidia:
          stream << " Vendor: NVidia" << '\n';
          stream << " Driver Version: "
                 << nvidia_driver_version_to_string(getDriverVersion()) << '\n';
          break;
        case DeviceVendor::kIntel:
          stream << " Vendor: Intel";
          stream << " Driver Version: " << p.driverVersion << '\n';
          break;
        case DeviceVendor::kAMD:
          stream << " Vendor: AMD";
          stream << " Driver Version: " << p.driverVersion << '\n';
          break;
        case DeviceVendor::kOther:
          stream << " Vendor: <unknown> id = " << p.vendorID << '\n';
          stream << " Driver Version: " << p.driverVersion << '\n';
          break;
      }
    }
  }

  if (do_log_queue_families) {
    logQueueFamilyProperties(stream, queue_family_props_);
  }
  if (do_log_memory_props) {
    VkPhysicalDeviceMemoryProperties mem_props;
    vkGetPhysicalDeviceMemoryProperties(vk_physical_device_, &mem_props);
    logMemoryHeapProperties(stream, mem_props);
  }
  return stream;
}

}  // namespace gfx
