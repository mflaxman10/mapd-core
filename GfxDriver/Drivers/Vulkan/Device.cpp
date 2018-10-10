#include "Device.h"
#include "DeviceMemoryMgr.h"
#include "PhysicalDevice.h"
#include "Result.h"

// Excluded for now as they drag in too many other components for the initial PR
//#include "StagingContext.h"
//#include "Swapchain.h"

#include "../../RenderError.h"

#include <iostream>
#include <set>

namespace GfxDriver {
namespace Vulkan {

Device::Device(PhysicalDeviceShPtr physicalDevicePtr)
    : _pPhysicalDevice(physicalDevicePtr) {}

Device::~Device() {
  destroyDevice();
}

void Device::createDevice(DeviceShPtr pThisDevice,
                          const NameVector& requiredExtensions,
                          const VkPhysicalDeviceFeatures& requiredFeatures) {
  _pThis = pThisDevice;

  const QueueFamilyIndices& qf = _pPhysicalDevice->_getQueueFamilyIndices();
  std::vector<VkDeviceQueueCreateInfo> queueCreateInfos;
  std::set<int> uniqueQueueFamilies = {qf.graphics, qf.compute, qf.transfer, qf.present};

  // Create a single queue for each unique family index
  float queuePriority = 1.0f;
  for (int queueFamily : uniqueQueueFamilies) {
    VkDeviceQueueCreateInfo queueCreateInfo = {};
    queueCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queueCreateInfo.queueFamilyIndex = queueFamily;
    queueCreateInfo.queueCount = 1;
    queueCreateInfo.pQueuePriorities = &queuePriority;
    queueCreateInfos.push_back(queueCreateInfo);
  }

  // Create the device
  VkDeviceCreateInfo createInfo = {};
  createInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
  createInfo.queueCreateInfoCount = static_cast<uint32_t>(queueCreateInfos.size());
  createInfo.pQueueCreateInfos = queueCreateInfos.data();
  createInfo.pEnabledFeatures = &requiredFeatures;

  // Device extensions
  createInfo.enabledExtensionCount = static_cast<uint32_t>(requiredExtensions.size());
  createInfo.ppEnabledExtensionNames = requiredExtensions.data();

  CHECK_VKRESULT(
      vkCreateDevice(_pPhysicalDevice->getHandle(), &createInfo, nullptr, &_vkDevice),
      "Error creating VkDevice.");

  // get our queue handles
  _graphicsQueue._init(_vkDevice, qf.graphics, 0);
  _computeQueue._init(_vkDevice, qf.compute, 0);
  _transferQueue._init(_vkDevice, qf.transfer, 0);
  _presentQueue._init(_vkDevice, qf.present, 0);

  // create helper classes
  _pDvcMemoryMgr = std::make_shared<DeviceMemoryMgr>(pThisDevice);
  //	_pStagingContext = std::make_shared<StagingContext>(pThisDevice);
}

void Device::destroyDevice() {
  // Destroy everything in reverse order
  _pStagingContext = nullptr;
  _pDvcMemoryMgr = nullptr;

  if (_vkDevice != nullptr) {
    vkDestroyDevice(_vkDevice, nullptr);
    _vkDevice = nullptr;
  }
  _pPhysicalDevice = nullptr;
  _pThis = nullptr;
}

void Device::waitIdle() {
  CHECK(_vkDevice != VK_NULL_HANDLE);
  CHECK_VKRESULT(vkDeviceWaitIdle(_vkDevice), "Error waiting for device idle.");
}

PhysicalDeviceShPtr Device::getPhysicalDevice() const {
  return _pPhysicalDevice;
}

VkFormat Device::findSupportedFormat(const std::vector<VkFormat>& candidates,
                                     VkImageTiling tiling,
                                     VkFormatFeatureFlags features) {
  // TODO: check props.bufferFeatures
  for (VkFormat format : candidates) {
    VkFormatProperties props = _pPhysicalDevice->_getFormatProperties(format);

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

/*
SwapchainShPtr Device::createSwapchain(VulkanWSIPtr pVulkanWSI) {
        _pSwapchain = std::make_shared<Swapchain>(_pThis, pVulkanWSI);
        _pSwapchain->createSwapchain();
        _pSwapchain->createImageViews();
        return _pSwapchain;
}
*/

}  // namespace Vulkan
}  // namespace GfxDriver