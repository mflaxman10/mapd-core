#pragma once

#include <vulkan/vulkan.h>

namespace gfx {

class VulkanPlatform;

class VulkanDebugUtils {
 public:
  explicit VulkanDebugUtils(const VulkanPlatform& platform, VkInstance vk_instance);
  ~VulkanDebugUtils();
  VulkanDebugUtils() = delete;

 private:
  const VulkanPlatform& platform_;
  VkInstance vk_instance_;

  VkDebugUtilsMessengerEXT debug_utils_messenger_;

  PFN_vkCreateDebugUtilsMessengerEXT vkCreateDebugUtilsMessengerEXT_;
  PFN_vkDestroyDebugUtilsMessengerEXT vkDestroyDebugUtilsMessengerEXT_;

  void init();
  void shutdown();
};

}  // namespace gfx
