#pragma once

#include <array>
#include <vector>

#include <vulkan/vulkan.h>
#include <boost/noncopyable.hpp>

#include "GfxDriver/Drivers/Vulkan/Types.h"
#include "Shared/uuid.h"

namespace GfxDriver {
namespace Vulkan {

struct QueueFamilyIndices {
  int32_t graphics = -1;
  int32_t compute = -1;
  int32_t transfer = -1;
};

class PhysicalDevice : boost::noncopyable {
 public:
  explicit PhysicalDevice(const VkPhysicalDevice device);
  PhysicalDevice() = delete;
  ~PhysicalDevice() = default;

  void init(VkPhysicalDevice device, VkSurfaceKHR surface);
  const VkPhysicalDevice getHandle() const { return vk_physical_device_; }
  const omnisci::UUID getUUID() const { return uuid_; }

  const VkPhysicalDeviceFeatures& getFeatures() const { return device_features_; }

  // Detailed logging
  void logInfo(bool do_log_queue_families, bool do_log_memory_props) const;

 private:
  VkPhysicalDevice vk_physical_device_;
  omnisci::UUID uuid_;

  // extensions
  bool are_extensions_enumerated_;
  std::vector<VkExtensionProperties> available_extensions_;

  // queue families
  bool are_queue_families_complete_;
  std::vector<VkQueueFamilyProperties> queue_family_props_;
  QueueFamilyIndices queue_family_indices_;

  // features and properties
  VkPhysicalDeviceFeatures device_features_;
  struct {
    // General properties and features
    VkPhysicalDeviceProperties base;

    // Extended properties of interest
    VkPhysicalDeviceMaintenance3Properties maintenance3;
    VkExternalBufferProperties external_buffer;
    VkExternalImageFormatProperties external_image_format;
    VkExternalFenceProperties external_fence;
    VkExternalSemaphoreProperties external_semaphore;
    VkPhysicalDeviceShaderAtomicInt64FeaturesKHR shader_atomic_int64;
  } properties_;

  void findQueueFamilies();
  const QueueFamilyIndices& getQueueFamilyIndices() const {
    return queue_family_indices_;
  }

  void queryExtensionSupport();
  bool supportsExtensions(const NameVector& required_extensions);
  bool supportsExtension(const std::string& extension);
  bool supportsQueueFamilies() const;
  VkFormatProperties getFormatProperties(VkFormat format) const;

  friend class Device;
};

}  // namespace Vulkan
}  // namespace GfxDriver
