#ifndef GFXDRIVER_VULKAN_PLATFORM_H_
#define GFXDRIVER_VULKAN_PLATFORM_H_

#include <vulkan/vulkan.h>

#include "Types.h"

namespace GfxDriver {
namespace Vulkan {

/**
 * Wrapper around the platform specific loading code. This class is responsible for
 * initializing the standard Vulkan loader, resolving the handful of functions that
 * need resolving manually, and creating a VkInstance. It will also handle the
 * instantiation of the WSI wrapper appropriate for the current platform, handling
 * display surface creation.
 * */
class Platform {
 public:
  Platform();
  ~Platform();

  InstanceUqPtr createInstance();
  void destroyInstance(InstanceUqPtr instancePtr);

  Platform(const Platform&) = delete;
  Platform& operator=(const Platform&) = delete;

 private:
  BaseVulkanWSIShPtr _wsiPtr;

  struct {
    void* handle;
    PFN_vkEnumerateInstanceExtensionProperties EnumerateInstanceExtensionProperties;
    PFN_vkGetInstanceProcAddr GetInstanceProcAddr;
  } _loader;

  struct {
    VkDebugReportCallbackEXT callback;
    PFN_vkCreateDebugReportCallbackEXT CreateDebugReportCallbackEXT;
    PFN_vkDestroyDebugReportCallbackEXT DestroyDebugReportCallbackEXT;
  } _layers;

  void _initLayerDebugCallback(VkInstance instance);

  // Optional VkSurface creation. This is not required for off screen
  // rendering. For proper on-screen rendering using VkSwapchain
  // the surface must exist before selecting a physical device,
  // since not all devices will support a swapchain for our window
  // void _createSurface();
};

}  // namespace Vulkan
}  // namespace GfxDriver

#endif  // GFXDRIVER_VULKAN_PLATFORM_H_
