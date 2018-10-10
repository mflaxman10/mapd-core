#include <vulkan/vulkan.h>

#include "Instance.h"
#include "Platform.h"
#include "Result.h"

#include "../../RenderError.h"

#include <dlfcn.h>
#include <sstream>
#include <vector>

#ifdef NDEBUG
#define USE_VALIDATION_LAYERS 0
#else
#define USE_VALIDATION_LAYERS 1
#endif
// When a validation layer reports an actual error, return true from the layer callback to
// indicate that the Vulkan call be checked should abort. Calls that return a VkResult
// will return VK_ERROR_VALIDATION_FAILED_EXT.
#define FAIL_ON_VALIDATION_ERROR 0

namespace GfxDriver {
namespace Vulkan {

const NameVector reqInstanceExtensions = {VK_EXT_DEBUG_REPORT_EXTENSION_NAME};
#if USE_VALIDATION_LAYERS
const NameVector validationLayers = {"VK_LAYER_LUNARG_standard_validation"};
#else
const NameVector validationLayers{};
#endif

const NameVector requiredDeviceExtensions = {
    // Not using swapchains yet
    // VK_KHR_SWAPCHAIN_EXTENSION_NAME,

    // Included in core vulkan 1.1
    // If we decide to support pre-1.1 we'll need to check the following as well
    // VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME,
    // VK_KHR_EXTERNAL_MEMORY_CAPABILITIES_EXTENSION_NAME,
    // VK_KHR_EXTERNAL_FENCE_CAPABILITIES_EXTENSION_NAME,
    // VK_KHR_EXTERNAL_SEMAPHORE_CAPABILITIES_EXTENSION_NAME
};

Platform::Platform() : _loader{}, _layers{} {
  _loader.handle = dlopen("libvulkan.so.1", RTLD_LAZY | RTLD_LOCAL);
  if (_loader.handle == nullptr) {
    LOG(ERROR) << "Failed to load libvulkan.so.1";
    // TODO(scb): Log should indicate how to install the system vulkan
    // loader (e.g. apt install libvulkan on Ubuntu).
    THROW_RUNTIME_EX("Failed to load libVulkan.");
  }

  // Resolve vkGetInstanceProcAddr from the dynamic library, so we can
  // use it to load the other Instance functions we need.
  _loader.GetInstanceProcAddr =
      (PFN_vkGetInstanceProcAddr)dlsym(_loader.handle, "vkGetInstanceProcAddr");
  RUNTIME_EX_ASSERT(_loader.GetInstanceProcAddr,
                    "Vulkan: Loader does not export vkGetInstanceProcAddr");

  // Check for presence of vkEnumerateInstanceVersion which was not added until Vulkan 1.1
  // We don't bother caching this function pointer as we only call it here.
  PFN_vkEnumerateInstanceVersion my_EnumerateInstanceVersion =
      (PFN_vkEnumerateInstanceVersion)vkGetInstanceProcAddr(VK_NULL_HANDLE,
                                                            "vkEnumerateInstanceVersion");
  if (my_EnumerateInstanceVersion != nullptr) {
    // Log instance API version
    uint32_t api_version = 0;
    CHECK_VKRESULT(my_EnumerateInstanceVersion(&api_version),
                   "Error retrieving Vulkan API version");

    LOG(INFO) << "Vulkan Instance API version: " << VK_VERSION_MAJOR(api_version) << "."
              << VK_VERSION_MINOR(api_version) << "." << VK_VERSION_PATCH(api_version);
  } else {
    // System has a Vulkan 1.0 loader and needs to be updated.
    // TODO(scb): documentation on how to update on common platforms.
    THROW_RUNTIME_EX("System Vulkan loader is not Vulkan 1.1 capable. Please update.")
  }

  // Get function pointer for enumerating Instance extensions
  _loader.EnumerateInstanceExtensionProperties =
      (PFN_vkEnumerateInstanceExtensionProperties)vkGetInstanceProcAddr(
          VK_NULL_HANDLE, "vkEnumerateInstanceExtensionProperties");
  RUNTIME_EX_ASSERT(_loader.EnumerateInstanceExtensionProperties,
                    "Vulkan: Failed to retrieve vkEnumerateInstanceExtensionProperties");
}

Platform::~Platform() {
  _wsiPtr = nullptr;

  if (_loader.handle != nullptr) {
    dlclose(_loader.handle);
    _loader.handle = nullptr;
  }
}

InstanceUqPtr Platform::createInstance() {
  InstanceUqPtr instancePtr =
      std::make_unique<Instance>(nullptr, reqInstanceExtensions, validationLayers);
  RUNTIME_EX_ASSERT(instancePtr, "Error creating Vulkan instance.");

#if USE_VALIDATION_LAYERS
  _initLayerDebugCallback(instancePtr->getHandle());
#endif

  return instancePtr;
}

void Platform::destroyInstance(InstanceUqPtr instancePtr) {
  if (_layers.callback != nullptr) {
    CHECK(_layers.DestroyDebugReportCallbackEXT);
    _layers.DestroyDebugReportCallbackEXT(
        instancePtr->getHandle(), _layers.callback, nullptr);
  }

  instancePtr = nullptr;
}

static VKAPI_ATTR VkBool32 VKAPI_CALL debugCallbackFn(VkDebugReportFlagsEXT flags,
                                                      VkDebugReportObjectTypeEXT objType,
                                                      uint64_t obj,
                                                      size_t location,
                                                      int32_t code,
                                                      const char* layerPrefix,
                                                      const char* msg,
                                                      void* userData) {
  std::ostringstream logmsg;
  VkBool32 rtn = VK_FALSE;  // default is don't abort
  if (flags & VK_DEBUG_REPORT_ERROR_BIT_EXT) {
    logmsg << "ERROR: ";
    if (FAIL_ON_VALIDATION_ERROR) {
      rtn = VK_TRUE;
    }
  } else if (flags & VK_DEBUG_REPORT_PERFORMANCE_WARNING_BIT_EXT) {
    logmsg << "PERF WARNING: ";
  } else if (flags & VK_DEBUG_REPORT_INFORMATION_BIT_EXT) {
    logmsg << "INFO: ";
  } else if (flags & VK_DEBUG_REPORT_DEBUG_BIT_EXT) {
    logmsg << "DEBUG: ";
  }
  logmsg << "[" << layerPrefix << "] Code " << code << " : " << msg;

  if (rtn == VK_TRUE) {
    LOG(ERROR) << "Vulkan validation layer:";
    LOG(ERROR) << logmsg.str();
  } else {
    LOG(WARNING) << "Vulkan validation layer:";
    LOG(WARNING) << logmsg.str();
  }

  return rtn;
}

void Platform::_initLayerDebugCallback(VkInstance instance) {
  CHECK(instance != VK_NULL_HANDLE);

  _layers.CreateDebugReportCallbackEXT =
      (PFN_vkCreateDebugReportCallbackEXT)vkGetInstanceProcAddr(
          instance, "vkCreateDebugReportCallbackEXT");
  CHECK(_layers.CreateDebugReportCallbackEXT);

  _layers.DestroyDebugReportCallbackEXT =
      (PFN_vkDestroyDebugReportCallbackEXT)vkGetInstanceProcAddr(
          instance, "vkDestroyDebugReportCallbackEXT");
  CHECK(_layers.DestroyDebugReportCallbackEXT);

  VkDebugReportCallbackCreateInfoEXT createInfo = {};
  createInfo.sType = VK_STRUCTURE_TYPE_DEBUG_REPORT_CALLBACK_CREATE_INFO_EXT;
  createInfo.flags = VK_DEBUG_REPORT_ERROR_BIT_EXT | VK_DEBUG_REPORT_WARNING_BIT_EXT;
  createInfo.pUserData = this;
  createInfo.pfnCallback = debugCallbackFn;

  CHECK_VKRESULT(_layers.CreateDebugReportCallbackEXT(
                     instance, &createInfo, nullptr, &_layers.callback),
                 "Failed to create VkDebugReportCallbackEXT");
}

// Ignore Surfaces for now
// void Platform::_createSurface() {
//   CHECK_VKRESULT(_wsiPtr->createSurface(_vkInstance, &_vkSurface),
//                  "failed to create window surface!");
// }

}  // namespace Vulkan
}  // namespace GfxDriver