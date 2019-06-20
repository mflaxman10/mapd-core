#ifndef GFXDRIVER_VULKAN_RESULT_H_
#define GFXDRIVER_VULKAN_RESULT_H_

#include "Shared/Logger.h"

#include <vulkan/vulkan.h>

#include <exception>
#include <string>

namespace GfxDriver {
namespace Vulkan {

const std::string& VulkanResultToStr(VkResult result);
const std::string& VulkanDebugReportObjectTypeToStr(VkDebugReportObjectTypeEXT type);
void handleVulkanError(VkResult result,
                       const std::string& msg,
                       const char* file,
                       int line);

// Unlike OpenGL here is little to no overhead in checking for errors since we're just
// checking function return status. Robust error checking is handled by validation layers
// which are disabled in optimized builds.
#define CHECK_VKRESULT(res, msg)                     \
  if (res != VK_SUCCESS) {                           \
    handleVulkanError(res, msg, __FILE__, __LINE__); \
  }

}  // namespace Vulkan
}  // namespace GfxDriver

#endif  // GFXDRIVER_VULKAN_RESULT_H_
