#include "GfxDriver/Drivers/Vulkan/Instance.h"

#include <cstring>
#include <iostream>
#include <set>

#include "GfxDriver/Drivers/Vulkan/Device.h"
#include "GfxDriver/Drivers/Vulkan/PhysicalDevice.h"
#include "GfxDriver/Drivers/Vulkan/Result.h"
#include "GfxDriver/RenderError.h"
#include "MapDRelease.h"

namespace GfxDriver {
namespace Vulkan {

Instance::Instance(const NameVector& req_instance_extensions,
                   const NameVector& validation_layers)
    : vk_instance_(VK_NULL_HANDLE) {
  auto app_version =
      VK_MAKE_VERSION(MAPD_VERSION_MAJOR, MAPD_VERSION_MINOR, MAPD_VERSION_PATCH);
  VkApplicationInfo app_info = {};
  app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  // TODO(scb): There is no actual core string for the application name. We need to decide
  // on app name versus engine name as well.
  app_info.pApplicationName =
      std::string("omniscicb-" + MAPD_EDITION + "-edition").c_str();
  app_info.applicationVersion = app_version;
  app_info.pEngineName = "omniscidb";
  app_info.engineVersion = app_version;
  app_info.apiVersion = VK_API_VERSION_1_1;

  VkInstanceCreateInfo create_info = {};
  create_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  create_info.pApplicationInfo = &app_info;

  create_info.enabledExtensionCount =
      static_cast<uint32_t>(req_instance_extensions.size());
  create_info.ppEnabledExtensionNames = req_instance_extensions.data();

  create_info.enabledLayerCount = static_cast<uint32_t>(validation_layers.size());
  create_info.ppEnabledLayerNames = validation_layers.data();

  CHECK_VKRESULT(vkCreateInstance(&create_info, nullptr, &vk_instance_),
                 "Error creating Vulkan instance");

  enumerateDevices();
}

Instance::~Instance() {
  physical_devices_.clear();
  vkDestroyInstance(vk_instance_, nullptr);
}

uint32_t Instance::getNumGpus() {
  return static_cast<uint32_t>(physical_devices_.size());
}

void Instance::enumerateDevices() {
  if (!physical_devices_.empty()) {
    return;
  }
  uint32_t device_count = 0;

  // TODO(scb): PhysicalDeviceGroups
  CHECK_VKRESULT(vkEnumeratePhysicalDevices(vk_instance_, &device_count, nullptr),
                 "Error getting Vulkan device count");
  RUNTIME_EX_ASSERT(device_count > 0, "No Vulkan compatible devices found");

  VLOG(1) << "Found " << device_count << " Vulkan compatible devices.";

  std::vector<VkPhysicalDevice> vk_devices(device_count);
  CHECK_VKRESULT(
      vkEnumeratePhysicalDevices(vk_instance_, &device_count, vk_devices.data()),
      "Error enumerating Vulkan devices");

  for (const auto vk_device : vk_devices) {
    auto physical_device = std::make_unique<PhysicalDevice>(vk_device);
    auto const& [itr, result] = physical_devices_.try_emplace(physical_device->getUUID(),
                                                              std::move(physical_device));
    RUNTIME_EX_ASSERT(
        result,
        "Failed to insert Vulkan physical device into map");  // TODO: disable rendering
    // TODO(scb): expose logging options (cmake or command line?)
    // Most device logging is at verbose level 1 so will not show up a default INFO level
    itr->second->logInfo(true, true);
  }
}

// TODO(scb) rework suitability checks. Could just pass a lambda to createDevice so
// the caller can filter (will revisit when integratng CudaMgr changes)
bool Instance::isDeviceSuitable(const PhysicalDevice& device) const {
  // Look for a discrete GPU (don't want to run on the integrated GPU on laptops)
  // if (device.getProperties().deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
  //   if (!device.supportsExtensions(requiredDeviceExtensions)) {
  //     return false;
  //   }

  //   // TODO: required features should be app controllable
  //   const VkPhysicalDeviceFeatures& supportedFeatures = device.getFeatures();
  //   bool featuresSupported = supportedFeatures.samplerAnisotropy;

  //   if (!featuresSupported) {
  //     return false;
  //   }

  // if (!device.supportsQueueFamilies()) {
  //   return false;
  // }

  return false;
}

DeviceUqPtr Instance::createDeviceMatchingUUID(const omnisci::UUID uuid) {
  auto const& physical_device_itr = physical_devices_.find(uuid);
  if (physical_device_itr != physical_devices_.end()) {
    // Configure logical device
    auto device = std::make_unique<Device>(*physical_device_itr->second);
    // TODO(scb): we should check that the physical device supports the set of features
    // we need to enable before attempting to created the device. We can either check
    // each feature explicitly to allow detailed logging, or just do a brute force && of
    // each VkBool32 in the struct.
    VkPhysicalDeviceFeatures required_features = {};
    required_features.geometryShader = VK_TRUE;
    required_features.multiDrawIndirect = VK_TRUE;
    required_features.largePoints = VK_TRUE;
    required_features.fragmentStoresAndAtomics = VK_TRUE;
    required_features.shaderFloat64 = VK_TRUE;
    required_features.shaderInt64 = VK_TRUE;
    // profiling only
    required_features.pipelineStatisticsQuery = VK_TRUE;

    // TODO(scb): required extensions
    NameVector req_extensions;
    device->createDevice(req_extensions, required_features);
    return device;
  } else {
    // TODO(scb): We should provide a rich log entry for device mismatches
    THROW_RUNTIME_EX("Unable to find Vulkan device matching the Cuda device UUID.");
    return nullptr;
  }
}

}  // namespace Vulkan
}  // namespace GfxDriver
