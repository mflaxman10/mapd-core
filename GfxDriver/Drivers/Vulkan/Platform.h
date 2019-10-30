#pragma once

#include <vulkan/vulkan.h>
#include <boost/noncopyable.hpp>

#include "GfxDriver/Drivers/Vulkan/Types.h"

namespace GfxDriver {
namespace Vulkan {

/**
 * Wrapper around the platform specific loading code. This class is responsible for
 * initializing the standard Vulkan loader, resolving the handful of functions that
 * need resolving manually, and creating a VkInstance. It will also handle the
 * instantiation of the WSI wrapper appropriate for the current platform, handling
 * display surface creation.
 * */
class Platform : boost::noncopyable {
 public:
  Platform();
  ~Platform();

  InstanceUqPtr createInstance();
  void destroyInstance(InstanceUqPtr instance);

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

  void initLayerDebugCallback(VkInstance instance);
};

}  // namespace Vulkan
}  // namespace GfxDriver
