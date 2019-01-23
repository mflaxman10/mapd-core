#include "Instance.h"

#include "BaseVulkanWSI.h"
#include "Device.h"
#include "PhysicalDevice.h"
#include "Result.h"

#include "../../RenderError.h"

#include <MapDRelease.h>

#include <cstring>
#include <iostream>
#include <set>

namespace GfxDriver {
namespace Vulkan {

Instance::Instance(BaseVulkanWSIShPtr wsiPtr,
                   const NameVector& reqInstanceExtensions,
                   const NameVector& validationLayers)
    : _vkInstance(VK_NULL_HANDLE) {
  auto appVersion =
      VK_MAKE_VERSION(MAPD_VERSION_MAJOR, MAPD_VERSION_MINOR, MAPD_VERSION_PATCH);
  VkApplicationInfo appInfo = {};
  appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  // TODO(scb): There is no actual core string for the application name. We need to decide
  // on app name versus engine name as well.
  appInfo.pApplicationName = std::string("OmniSci " + MAPD_EDITION + " Edition").c_str();
  appInfo.applicationVersion = appVersion;
  appInfo.pEngineName = "OmniSci-Core";
  appInfo.engineVersion = appVersion;
  appInfo.apiVersion = VK_API_VERSION_1_1;

  VkInstanceCreateInfo createInfo = {};
  createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  createInfo.pApplicationInfo = &appInfo;

  createInfo.enabledExtensionCount = static_cast<uint32_t>(reqInstanceExtensions.size());
  createInfo.ppEnabledExtensionNames = reqInstanceExtensions.data();

  createInfo.enabledLayerCount = static_cast<uint32_t>(validationLayers.size());
  createInfo.ppEnabledLayerNames = validationLayers.data();

  CHECK_VKRESULT(vkCreateInstance(&createInfo, nullptr, &_vkInstance),
                 "Error creating Vulkan instance");

  _enumerateDevices();
}

Instance::~Instance() {
  _physicalDevices.resize(0);
  // destroy VkSurfaces after devices but before VkInstance
  if (_wsiPtr != nullptr) {
    _wsiPtr->destroySurface();
  }
  vkDestroyInstance(_vkInstance, nullptr);
}

uint32_t Instance::getNumGpus() {
  return static_cast<uint32_t>(_physicalDevices.size());
}

void Instance::_enumerateDevices() {
  if (!_physicalDevices.empty()) {
    return;
  }
  uint32_t device_count = 0;

  // TODO(scb): PhysicalDeviceGroups
  CHECK_VKRESULT(vkEnumeratePhysicalDevices(_vkInstance, &device_count, nullptr),
                 "Error getting Vulkan device count");
  RUNTIME_EX_ASSERT(device_count > 0, "No Vulkan compatible devices found");

  VLOG(1) << "Found " << device_count << " Vulkan compatible devices.";

  std::vector<VkPhysicalDevice> devices(device_count);
  CHECK_VKRESULT(vkEnumeratePhysicalDevices(_vkInstance, &device_count, devices.data()),
                 "Error enumerating Vulkan devices");

  for (const auto device : devices) {
    _physicalDevices.emplace_back(std::make_shared<PhysicalDevice>(device, nullptr));
    RUNTIME_EX_ASSERT(_physicalDevices.back(), "Error creating PhysicalDevice");
    // TODO(scb): expose logging options (cmake or command line?)
    // Most device logging is at verbose level 1 so will not show up at default INFO level
    _physicalDevices.back()->logInfo(true, true);
  }
}

// Guts commented out temporarily for first PR
bool Instance::_isDeviceSuitable(const PhysicalDeviceShPtr& pDevice) const {
  // Look for a discrete GPU (don't want to run on the integrated GPU on laptops)
  // if (pDevice->getProperties().deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
  //   if (!pDevice->supportsExtensions(requiredDeviceExtensions)) {
  //     return false;
  //   }

  //   // TODO: required features should be app controllable
  //   const VkPhysicalDeviceFeatures& supportedFeatures = pDevice->getFeatures();
  //   bool featuresSupported = supportedFeatures.samplerAnisotropy;

  //   if (!featuresSupported) {
  //     return false;
  //   }

  // if (!pDevice->supportsQueueFamilies()) {
  //   return false;
  // }

  //   // TODO: no swapchain needed for off-screen rendering
  //   bool swapChainAdequate = false;
  //   const SwapChainSupportDetails& swapChainSupport =
  //       pDevice->getSwapChainSupportDetails();
  //   // TODO: more explicit swapchain support. for now just need a format and a present
  //   // mode
  //   swapChainAdequate =
  //       !swapChainSupport.formats.empty() && !swapChainSupport.presentModes.empty();

  //   return swapChainAdequate;
  // }

  return false;
}

DeviceShPtr Instance::createDeviceMatchingUUID(const uint8_t uuid[VK_UUID_SIZE]) {
  for (auto physicalDevice : _physicalDevices) {
    if (physicalDevice->matchesUUID(uuid)) {
      auto device = std::make_shared<Device>(physicalDevice);
      // TODO(scb): we should check that the physical device supports the set of features
      // we need to enable before attempting to created the device. We can either check
      // each feature explicitly to allow detailed logging, or just do a brute force && of
      // each VkBool32 in the struct. Punting on this for now to get this landed (and
      // since I expect this all to evolve with Cuda device pairing vs straight
      // rendering).
      VkPhysicalDeviceFeatures reqFeatures = {};
      reqFeatures.geometryShader = VK_TRUE;
      reqFeatures.multiDrawIndirect = VK_TRUE;
      reqFeatures.largePoints = VK_TRUE;
      reqFeatures.fragmentStoresAndAtomics = VK_TRUE;
      reqFeatures.shaderFloat64 = VK_TRUE;
      reqFeatures.shaderInt64 = VK_TRUE;
      // profiling only
      reqFeatures.pipelineStatisticsQuery = VK_TRUE;

      NameVector reqExtensions;

      device->createDevice(device, reqExtensions, reqFeatures);
      return device;
    }
  }
  // TODO(scb): We should provide a rich log entry for device mismatches, but I want to
  // wait until we have a clean pairing API for matching with Cuda by UUID.
  THROW_RUNTIME_EX("Unable to find Vulkan device matching the Cuda device UUID.");
  return nullptr;
}

}  // namespace Vulkan
}  // namespace GfxDriver