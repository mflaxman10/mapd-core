#ifndef GFXDRIVER_VULKAN_DEVICE_H_
#define GFXDRIVER_VULKAN_DEVICE_H_

#include <vulkan/vulkan.h>

#include "Queue.h"
#include "Types.h"

#include <vector>

namespace GfxDriver {
namespace Vulkan {

/**
 * VkDevice wrapper and DeviceContext implementation.
 * This will ultimately inherit from DeviceContext, but keeping it standalone for now
 * until DeviceContext is a bit cleaner (we could stub out the raster and other state
 * stuff but until we're actually trying to use this in place of the OpenGLContext
 * to do actual rendering, the DeviceContext parent is not needed).
 * */
class Device {
 public:
  explicit Device(PhysicalDeviceShPtr physicalDevicePtr);
  ~Device();

  // Create the logical device and get queue handles
  void createDevice(DeviceShPtr thisPtr,
                    const NameVector& requiredExtensions,
                    const VkPhysicalDeviceFeatures& requiredFeatures);

  // Destroy the logical device and clean up
  void destroyDevice();

  // Only valid after createDevice
  void waitIdle();

  const VkDevice getHandle() const { return _vkDevice; }

  PhysicalDeviceShPtr getPhysicalDevice() const;
  const VkPhysicalDevice getPhysicalDeviceHandle() const;

  // Support classes
  DeviceMemoryMgrShPtr getMemoryManager() const { return _pDvcMemoryMgr; }
  StagingContextShPtr getStagingContext() const { return _pStagingContext; }

  // Command queues
  Queue& getGraphicsQueue() { return _graphicsQueue; }
  Queue& getComputeQueue() { return _computeQueue; }
  Queue& getTransferQueue() { return _transferQueue; }
  Queue& getPresentQueue() { return _presentQueue; }

  // Utility functions

  // Given a list of canditate image formats, tiling modes, and features
  // return the format supported on this device. Candidates should be ordered by
  // preference.
  // e.g. {VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT}
  VkFormat findSupportedFormat(const std::vector<VkFormat>& candidates,
                               VkImageTiling tiling,
                               VkFormatFeatureFlags features);

  Device() = delete;
  Device(const Device&) = delete;
  const Device& operator=(const Device&) = delete;

 private:
  DeviceShPtr _pThis;
  PhysicalDeviceShPtr _pPhysicalDevice;
  DeviceMemoryMgrShPtr _pDvcMemoryMgr;
  StagingContextShPtr _pStagingContext;

  VkDevice _vkDevice;

  Queue _graphicsQueue;
  Queue _computeQueue;
  Queue _transferQueue;
  Queue _presentQueue;
};

}  // namespace Vulkan
}  // namespace GfxDriver

#endif  // GFXDRIVER_VULKAN_DEVICE_H_
