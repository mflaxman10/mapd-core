#pragma once

#include <exception>
#include <string_view>

#include <vulkan/vulkan.h>

#include "Shared/Logger.h"

namespace GfxDriver {
namespace Vulkan {

std::string_view vulkan_result_to_string(VkResult result);
std::string_view vulkan_debug_report_object_Type_to_str(VkDebugReportObjectTypeEXT type);
void handle_vulkan_error(VkResult result,
                         std::string_view msg,
                         const char* file,
                         int line);

// Unlike OpenGL here is little to no overhead in checking for errors since we're just
// checking function return status. Robust error checking is handled by validation layers
// which are disabled in optimized builds.
#define CHECK_VKRESULT(res, msg)                       \
  if (res != VK_SUCCESS) {                             \
    handle_vulkan_error(res, msg, __FILE__, __LINE__); \
  }

}  // namespace Vulkan
}  // namespace GfxDriver
