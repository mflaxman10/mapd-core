#pragma once

#include <string>

#include <vulkan/vulkan.h>

namespace gfx {

class VulkanPlatform;

class VulkanDebugUtils {
 public:
  explicit VulkanDebugUtils(const VulkanPlatform& platform, VkInstance vk_instance);
  ~VulkanDebugUtils();
  VulkanDebugUtils() = delete;

  void nameVulkanObject(const VkDevice vk_device,
                        const uint32_t gpu_id,
                        const VkObjectType object_type,
                        const void* object_handle,
                        const std::string& object_name);

 private:
  const VulkanPlatform& platform_;
  VkInstance vk_instance_;

  VkDebugUtilsMessengerEXT debug_utils_messenger_;

  PFN_vkCreateDebugUtilsMessengerEXT vkCreateDebugUtilsMessengerEXT_;
  PFN_vkDestroyDebugUtilsMessengerEXT vkDestroyDebugUtilsMessengerEXT_;
  PFN_vkSetDebugUtilsObjectNameEXT vkSetDebugUtilsObjectNameEXT_;

  void init();
  void shutdown();
};

}  // namespace gfx
