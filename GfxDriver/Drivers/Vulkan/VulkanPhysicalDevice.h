#pragma once

#include <array>
#include <sstream>
#include <vector>

#include <vulkan/vulkan.h>
#include <boost/noncopyable.hpp>

#include "GfxDriver/Enums.h"
#include "GfxDriver/Types.h"
#include "Shared/uuid.h"

#define TEST_MEMORY_BUDGET_EXT 0

using CStrVector = std::vector<const char*>;

namespace gfx {

struct QueueFamilyIndices {
  static constexpr int32_t kUnitialized = -1;
  int32_t graphics = kUnitialized;
  int32_t compute = kUnitialized;
  int32_t transfer = kUnitialized;
};

class VulkanPhysicalDevice : boost::noncopyable {
 public:
  explicit VulkanPhysicalDevice(const VkPhysicalDevice device);
  VulkanPhysicalDevice() = delete;
  ~VulkanPhysicalDevice() = default;

  void init(VkPhysicalDevice device, VkSurfaceKHR surface);

  // Identifiers and feature support
  const VkPhysicalDevice getHandle() const { return vk_physical_device_; }
  const omnisci::UUID& getUUID() const { return uuid_; }

  std::string getName() const { return {properties_.base.deviceName}; }
  DeviceVendor getVendor() const { return properties_.vendor; }
  uint32_t getApiVersion() const { return properties_.base.apiVersion; }
  uint32_t getDriverVersion() const { return properties_.base.driverVersion; }
  const VkPhysicalDeviceFeatures& getFeatures() const { return device_features_; }
  const VkPhysicalDeviceLimits& getLimits() const { return properties_.base.limits; }

  // Supported queue families
  const QueueFamilyIndices& getQueueFamilyIndices() const {
    return queue_family_indices_;
  }

  // Get current memory utilization for all memory heaps
  VkPhysicalDeviceMemoryBudgetPropertiesEXT queryMemoryBudget();

  // Image format support
  VkFormatProperties getFormatProperties(VkFormat format) const;

  // Detailed logging
  std::stringstream buildLog(bool do_log_queue_families, bool do_log_memory_props) const;

 private:
  VkPhysicalDevice vk_physical_device_;
  omnisci::UUID uuid_;
  omnisci::UUID driver_uuid_;

  // extensions
  bool are_extensions_enumerated_;
  std::vector<VkExtensionProperties> available_extensions_;

  // queue families
  std::vector<VkQueueFamilyProperties> queue_family_props_;
  QueueFamilyIndices queue_family_indices_;

  // features and properties
  VkPhysicalDeviceFeatures device_features_;
  struct {
    // General properties and features
    VkPhysicalDeviceProperties base;

    DeviceVendor vendor;

    // Extended properties of interest
    VkPhysicalDeviceIDProperties id_props;
    VkPhysicalDeviceMaintenance3Properties maintenance3;
    VkExternalBufferProperties external_buffer;
    VkExternalImageFormatProperties external_image_format;
    VkExternalFenceProperties external_fence;
    VkExternalSemaphoreProperties external_semaphore;
    VkPhysicalDeviceShaderAtomicInt64FeaturesKHR shader_atomic_int64;
    VkPhysicalDeviceDriverPropertiesKHR driver_properties;
  } properties_;

  void findQueueFamilies();

  void queryExtensionSupport();
  bool supportsExtensions(const CStrVector& required_extensions);
  bool supportsExtension(const std::string& extension);
  bool supportsQueueFamilies() const;
};

}  // namespace gfx
