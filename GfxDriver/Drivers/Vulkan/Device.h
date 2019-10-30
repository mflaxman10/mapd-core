#pragma once

#include <vector>

#include <vulkan/vulkan.h>
#include <boost/noncopyable.hpp>

#include "GfxDriver/Drivers/Vulkan/Queue.h"
#include "GfxDriver/Drivers/Vulkan/Types.h"

namespace GfxDriver {
namespace Vulkan {

/**
 * VkDevice wrapper and DeviceContext implementation.
 * This will ultimately inherit from DeviceContext, but keeping it standalone for now
 * until DeviceContext is a bit cleaner (we could stub out the raster and other state
 * stuff but until we're actually trying to use this in place of the OpenGLContext
 * to do actual rendering, the DeviceContext parent is not needed).
 * */
class Device : boost::noncopyable {
 public:
  explicit Device(const PhysicalDevice& physical_device);
  Device() = delete;
  ~Device();

  // Create the logical device and get queue handles
  void createDevice(const NameVector& required_extensions,
                    const VkPhysicalDeviceFeatures& required_features);

  // Destroy the logical device and clean up
  void destroyDevice();

  // Only valid after createDevice
  void waitIdle();

  const VkDevice getHandle() const { return vk_device_; }

  const PhysicalDevice& getPhysicalDevice() const;
  const VkPhysicalDevice getPhysicalDeviceHandle() const;

  // Support classes
  const DeviceMemoryMgr& getMemoryManager() const { return *memory_mgr_; }

  // Command queues
  Queue& getGraphicsQueue() { return graphics_queue_; }
  Queue& getComputeQueue() { return compute_queue_; }
  Queue& getTransferQueue() { return transfer_queue_; }

  // Utility functions

  // Given a list of canditate image formats, tiling modes, and features
  // return the format supported on this device. Candidates should be ordered by
  // preference.
  // e.g. {VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT}
  VkFormat findSupportedFormat(const std::vector<VkFormat>& candidates,
                               VkImageTiling tiling,
                               VkFormatFeatureFlags features);

 private:
  const PhysicalDevice& physical_device_;
  DeviceMemoryMgrUqPtr memory_mgr_;

  VkDevice vk_device_;

  Queue graphics_queue_;
  Queue compute_queue_;
  Queue transfer_queue_;
};

}  // namespace Vulkan
}  // namespace GfxDriver
