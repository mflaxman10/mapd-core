#pragma once

#include <array>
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
  const VkPhysicalDevice getHandle() const { return vk_physical_device_; }
  const omnisci::UUID& getUUID() const { return uuid_; }

  DeviceVendor getVendor() const { return properties_.vendor; }
  const VkPhysicalDeviceFeatures& getFeatures() const { return device_features_; }
  const VkPhysicalDeviceLimits& getLimits() const { return properties_.base.limits; }
  const QueueFamilyIndices& getQueueFamilyIndices() const {
    return queue_family_indices_;
  }

#if TEST_MEMORY_BUDGET_EXT
  VkPhysicalDeviceMemoryBudgetPropertiesEXT queryMemoryBudgetProperties() const;
#endif

  VkFormatProperties getFormatProperties(VkFormat format) const;

  // Detailed logging
  void logInfo(bool do_log_queue_families, bool do_log_memory_props) const;

 private:
  VkPhysicalDevice vk_physical_device_;
  omnisci::UUID uuid_;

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
    VkPhysicalDeviceMaintenance3Properties maintenance3;
    VkExternalBufferProperties external_buffer;
    VkExternalImageFormatProperties external_image_format;
    VkExternalFenceProperties external_fence;
    VkExternalSemaphoreProperties external_semaphore;
    VkPhysicalDeviceShaderAtomicInt64FeaturesKHR shader_atomic_int64;
  } properties_;

  void findQueueFamilies();

  void queryExtensionSupport();
  bool supportsExtensions(const CStrVector& required_extensions);
  bool supportsExtension(const std::string& extension);
  bool supportsQueueFamilies() const;
};

}  // namespace gfx
