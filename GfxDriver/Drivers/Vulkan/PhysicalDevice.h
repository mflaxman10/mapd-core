#ifndef GFXDRIVER_VULKAN_PHYSICAL_DEVICE_H_
#define GFXDRIVER_VULKAN_PHYSICAL_DEVICE_H_

#include <vulkan/vulkan.h>

#include "Types.h"

#include <array>
#include <vector>

namespace GfxDriver {
namespace Vulkan {

class SwapChainSupportDetails {
 public:
  VkSurfaceCapabilitiesKHR capabilities;
  std::vector<VkSurfaceFormatKHR> formats;
  std::vector<VkPresentModeKHR> presentModes;
};

struct QueueFamilyIndices {
  int32_t graphics = -1;
  int32_t compute = -1;
  int32_t transfer = -1;
  int32_t present = -1;
};

class PhysicalDevice {
 public:
  explicit PhysicalDevice(const VkPhysicalDevice device, const VkSurfaceKHR surface);
  ~PhysicalDevice() = default;

  void init(VkPhysicalDevice device, VkSurfaceKHR surface);
  const VkPhysicalDevice getHandle() const { return _physicalDevice; }

  const VkPhysicalDeviceFeatures& getFeatures() const { return _deviceFeatures; }

  bool matchesUUID(const uint8_t other_uuid[]) const;

  // Surface / swapchain support
  const SwapChainSupportDetails& getSwapChainSupportDetails() const {
    return _swapChainDetails;
  }
  // must be called any time swapchain goes stale
  void querySwapChainSupport(const VkSurfaceKHR surface);

  // Detailed logging
  void logInfo(bool logQueueFamilies, bool logMemoryProps) const;

  PhysicalDevice() = delete;
  PhysicalDevice(const PhysicalDevice&) = delete;
  PhysicalDevice& operator=(const PhysicalDevice&) = delete;

 private:
  VkPhysicalDevice _physicalDevice;

  // extensions
  bool _bExtensionsEnumerated;
  std::vector<VkExtensionProperties> _availableExtensions;

  // queue families
  bool _bQueueFamiliesComplete;
  std::vector<VkQueueFamilyProperties> _queueFamilyProps;
  QueueFamilyIndices _queueFamilyIndices;

  // features and properties
  VkPhysicalDeviceFeatures _deviceFeatures;
  struct {
    // General properties and features
    VkPhysicalDeviceProperties base;
    VkPhysicalDeviceIDProperties id;

    // Extended properties of interest
    VkPhysicalDeviceMaintenance3Properties maintenance3;
    VkExternalBufferProperties extBuffer;
    VkExternalImageFormatProperties extImageFormat;
    VkExternalFenceProperties extFence;
    VkExternalSemaphoreProperties extSemaphore;
  } _props;

  SwapChainSupportDetails _swapChainDetails;

  void _findQueueFamilies(VkSurfaceKHR surface);
  const QueueFamilyIndices& _getQueueFamilyIndices() const { return _queueFamilyIndices; }

  void _queryExtensionSupport();
  bool _supportsExtensions(const NameVector& requiredExtensions);
  bool _supportsExtension(const std::string& extension);
  bool _supportsQueueFamilies() const;
  VkFormatProperties _getFormatProperties(VkFormat format) const;

  friend class Device;
};

}  // namespace Vulkan
}  // namespace GfxDriver
#endif  // GFXDRIVER_VULKAN_PHYSICAL_DEVICE_H_
