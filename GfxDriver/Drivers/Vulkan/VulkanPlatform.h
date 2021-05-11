#pragma once

#include <map>
#include <vector>

#include <vulkan/vulkan.h>
#include <boost/noncopyable.hpp>

#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Types.h"
#include "Shared/uuid.h"

namespace gfx {

class VulkanDriver;

void begin_renderdoc_vulkan_capture();
void end_renderdoc_vulkan_capture();

/**
 * Wrapper around the platform specific loading code. This class is responsible for
 * initializing the standard Vulkan loader, resolving the handful of functions that
 * need resolving manually, and creating a VkInstance. It will also handle the
 * instantiation of the WSI wrapper appropriate for the current platform, handling
 * display surface creation.
 * */
class VulkanPlatform : boost::noncopyable {
 public:
  explicit VulkanPlatform(const BaseDriver& driver);
  VulkanPlatform() = delete;
  ~VulkanPlatform();

  uint32_t getNumGpus() const;
  std::vector<omnisci::UUID> getUUIDs() const;

  DeviceCapabilityBits getHomogeneousCapabilityBits() const;

  // Find the VulkanPhysicalDevice that corresponds to the specified UUID and configure it
  // for rendering (provided it is suitable)
  DeviceContextUqPtr createDeviceContext(const omnisci::UUID uuid, const DeviceId gpu_id);

  // Debugging (public for access by callback)
  void debugCallback() const;

  // Validation message suppression
  // Primarily useful for suppression validation message handling during tests which
  // are known to create validation warning or error
  static void pushSuppressValidationMessages();
  static void popSuppressValidationMessages();
  static bool areValidationMessagesSuppressed();

 private:
  struct {
    void* handle;
    PFN_vkEnumerateInstanceExtensionProperties EnumerateInstanceExtensionProperties;
    PFN_vkGetInstanceProcAddr GetInstanceProcAddr;
  } loader_;

  struct {
    VkDebugReportCallbackEXT callback;
    PFN_vkCreateDebugReportCallbackEXT CreateDebugReportCallbackEXT;
    PFN_vkDestroyDebugReportCallbackEXT DestroyDebugReportCallbackEXT;
  } layers_;

  const BaseDriver& driver_;
  VkInstance vk_instance_;
  std::map<omnisci::UUID, std::unique_ptr<VulkanPhysicalDevice>> physical_devices_;
  static int32_t suppress_validation_count_;

  DeviceCapabilityBits capability_bits_;
  CStrVector enable_extensions_;

  // Vulkan loader
  void initLoader();
  void shutdownLoader();

  // Vulkan API instance
  void createInstance();
  void destroyInstance();

  // Validation layers
  void initLayerDebugCallback();

  // Physical device management
  void enumerateDevices();
  bool isDeviceSuitable(const VulkanPhysicalDevice& device) const;

  // Device groups
  void logDeviceGroups();

  // Debugging
  std::vector<VulkanDeviceContext*> all_device_contexts_;
};

}  // namespace gfx
