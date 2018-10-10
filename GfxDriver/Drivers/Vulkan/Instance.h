#ifndef GFXDRIVER_VULKAN_INSTANCE_H_
#define GFXDRIVER_VULKAN_INSTANCE_H_

#include <vulkan/vulkan.h>

#include "Types.h"

namespace GfxDriver {
namespace Vulkan {

class Instance {
 public:
  explicit Instance(BaseVulkanWSIShPtr wsiPtr,
                    const NameVector& reqInstanceExtensions,
                    const NameVector& validationLayers);
  ~Instance();

  const VkInstance getHandle() const { return _vkInstance; }

  uint32_t getNumGpus();

  // Find the PhysicalDevice that corresponds to the specified UUID and configure it
  // for rendering (provided it is suitable)
  DeviceShPtr createDeviceMatchingUUID(const uint8_t uuid[VK_UUID_SIZE]);

  Instance() = delete;
  Instance(const Instance&) = delete;
  const Instance& operator=(const Instance&) = delete;

 private:
  VkInstance _vkInstance;
  std::vector<PhysicalDeviceShPtr> _physicalDevices;
  BaseVulkanWSIShPtr _wsiPtr;

 private:
  void _setupDebugCallback();
  bool _checkValidationLayerSupport();

  // Device management
  void _enumerateDevices();
  bool _isDeviceSuitable(const PhysicalDeviceShPtr& devicePtr) const;
};

}  // namespace Vulkan
}  // namespace GfxDriver

#endif  // GFXDRIVER_VULKAN_INSTANCE_H_
