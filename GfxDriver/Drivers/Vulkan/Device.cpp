#include "GfxDriver/Drivers/Vulkan/Device.h"

#include <iostream>
#include <set>

#include "GfxDriver/Drivers/Vulkan/DeviceMemoryMgr.h"
#include "GfxDriver/Drivers/Vulkan/PhysicalDevice.h"
#include "GfxDriver/Drivers/Vulkan/Result.h"
#include "GfxDriver/RenderError.h"

namespace GfxDriver {
namespace Vulkan {

Device::Device(const PhysicalDevice& physical_device)
    : physical_device_(physical_device) {}

Device::~Device() {
  destroyDevice();
}

void Device::createDevice(const NameVector& required_extensions,
                          const VkPhysicalDeviceFeatures& required_features) {
  const QueueFamilyIndices& qf = physical_device_.getQueueFamilyIndices();
  std::vector<VkDeviceQueueCreateInfo> queue_create_infos;
  std::set<int> unique_queue_families = {qf.graphics, qf.compute, qf.transfer};

  // Create a single queue for each unique family index
  float queue_priority = 1.0f;
  for (int queue_family : unique_queue_families) {
    VkDeviceQueueCreateInfo queue_create_info = {};
    queue_create_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue_create_info.queueFamilyIndex = queue_family;
    queue_create_info.queueCount = 1;
    queue_create_info.pQueuePriorities = &queue_priority;
    queue_create_infos.push_back(queue_create_info);
  }

  // Create the device
  VkDeviceCreateInfo create_info = {};
  create_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
  create_info.queueCreateInfoCount = static_cast<uint32_t>(queue_create_infos.size());
  create_info.pQueueCreateInfos = queue_create_infos.data();
  create_info.pEnabledFeatures = &required_features;

  // Device extensions
  create_info.enabledExtensionCount = static_cast<uint32_t>(required_extensions.size());
  create_info.ppEnabledExtensionNames = required_extensions.data();

  CHECK_VKRESULT(
      vkCreateDevice(physical_device_.getHandle(), &create_info, nullptr, &vk_device_),
      "Error creating VkDevice.");

  // get our queue handles
  graphics_queue_.init(vk_device_, qf.graphics, 0);
  compute_queue_.init(vk_device_, qf.compute, 0);
  transfer_queue_.init(vk_device_, qf.transfer, 0);

  // create helper classes
  memory_mgr_ = std::make_unique<DeviceMemoryMgr>(*this);
}

void Device::destroyDevice() {
  // Destroy everything in reverse order
  memory_mgr_ = nullptr;

  if (vk_device_ != nullptr) {
    vkDestroyDevice(vk_device_, nullptr);
    vk_device_ = nullptr;
  }
}

void Device::waitIdle() {
  CHECK(vk_device_ != VK_NULL_HANDLE);
  CHECK_VKRESULT(vkDeviceWaitIdle(vk_device_), "Error waiting for device idle.");
}

const PhysicalDevice& Device::getPhysicalDevice() const {
  return physical_device_;
}

VkFormat Device::findSupportedFormat(const std::vector<VkFormat>& candidates,
                                     VkImageTiling tiling,
                                     VkFormatFeatureFlags features) {
  // TODO: check props.bufferFeatures
  for (VkFormat format : candidates) {
    VkFormatProperties props = physical_device_.getFormatProperties(format);

    if (tiling == VK_IMAGE_TILING_LINEAR &&
        (props.linearTilingFeatures & features) == features) {
      return format;
    } else if (tiling == VK_IMAGE_TILING_OPTIMAL &&
               (props.optimalTilingFeatures & features) == features) {
      return format;
    }
  }

  THROW_RUNTIME_EX("Failed to find suitable image format.");
}

}  // namespace Vulkan
}  // namespace GfxDriver
