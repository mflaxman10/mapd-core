#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"

#include "GfxDriver/Drivers/Vulkan/Commands/FenceManager.h"
#include "GfxDriver/Drivers/Vulkan/Commands/StagingContext.h"
#include "GfxDriver/Drivers/Vulkan/Commands/VulkanCommandExecutor.h"
#include "GfxDriver/Drivers/Vulkan/Resources/Utils.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanResourceManager.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
namespace gfx {

VulkanDeviceContext::VulkanDeviceContext(const BaseDriver& driver,
                                         const DeviceId gpu_id,
                                         const VulkanPhysicalDevice& physical_device)
    : DeviceContext(driver), gpu_id_(gpu_id), physical_device_(physical_device) {}

VulkanDeviceContext::~VulkanDeviceContext() {
  destructBase();
  destroyDevice();
}

void VulkanDeviceContext::createDevice(
    const CStrVector& required_extensions,
    const VkPhysicalDeviceFeatures& required_features) {
  //
  // Init queue create infos
  //
  const QueueFamilyIndices& qf = physical_device_.getQueueFamilyIndices();
  CHECK_NE(qf.graphics, QueueFamilyIndices::kUnitialized);  // required
  std::set<int> unique_queue_families{qf.graphics};
  if (qf.compute != QueueFamilyIndices::kUnitialized) {
    unique_queue_families.insert(qf.compute);
  }
  if (qf.transfer != QueueFamilyIndices::kUnitialized) {
    unique_queue_families.insert(qf.transfer);
  }

  // Create a single queue for each unique family index
  float queue_priority = 1.0f;
  std::vector<VkDeviceQueueCreateInfo> queue_create_infos;
  for (int queue_family : unique_queue_families) {
    VkDeviceQueueCreateInfo queue_create_info = {};
    queue_create_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue_create_info.queueFamilyIndex = queue_family;
    queue_create_info.queueCount = 1;
    queue_create_info.pQueuePriorities = &queue_priority;
    queue_create_infos.push_back(queue_create_info);
  }

  //
  // Create the device
  //
  VkDeviceCreateInfo create_info = {};
  create_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
  create_info.queueCreateInfoCount = static_cast<uint32_t>(queue_create_infos.size());
  create_info.pQueueCreateInfos = queue_create_infos.data();
  create_info.pEnabledFeatures = &required_features;

  // Device extensions
  create_info.enabledExtensionCount = static_cast<uint32_t>(required_extensions.size());
  create_info.ppEnabledExtensionNames = required_extensions.data();

  CHECK_VKRESULT(
      vkCreateDevice(physical_device_.getHandle(), &create_info, nullptr, &vk_device_),
      "Error creating VkDevice.");

  // create and init queue wrappers
  graphics_queue_ = std::make_unique<VulkanQueue>();
  graphics_queue_->init(vk_device_, qf.graphics, 0);
  if (qf.compute != QueueFamilyIndices::kUnitialized) {
    compute_queue_ = std::make_unique<VulkanQueue>();
    compute_queue_->init(vk_device_, qf.compute, 0);
  }
  if (qf.transfer != QueueFamilyIndices::kUnitialized) {
    transfer_queue_ = std::make_unique<VulkanQueue>();
    transfer_queue_->init(vk_device_, qf.transfer, 0);
  }

  // create helper classes
  memory_mgr_ = std::make_unique<VulkanMemoryMgr>(*this);
  fence_mgr_ = std::make_unique<FenceManager>(*this);
  staging_context_ = std::make_unique<StagingContext>(*this);

  // populate DeviceLimits
  auto const& vk_limits = physical_device_.getLimits();
  limits_.max_uniform_buffer_size = vk_limits.maxUniformBufferRange;
  limits_.uniform_buffer_alignment = vk_limits.minUniformBufferOffsetAlignment;
  limits_.max_shader_storage_buffer_size = vk_limits.maxStorageBufferRange;
  limits_.shader_storage_buffer_alignment = vk_limits.minStorageBufferOffsetAlignment;
}

void VulkanDeviceContext::destroyDevice() {
  // Destroy everything in reverse order
  staging_context_ = nullptr;
  fence_mgr_ = nullptr;
  memory_mgr_ = nullptr;

  if (vk_device_ != nullptr) {
    vkDestroyDevice(vk_device_, nullptr);
    vk_device_ = nullptr;
  }
}

void VulkanDeviceContext::waitIdle() {
  CHECK(vk_device_ != VK_NULL_HANDLE);
  CHECK_VKRESULT(vkDeviceWaitIdle(vk_device_), "Error waiting for device idle.");
}

const VulkanPhysicalDevice& VulkanDeviceContext::getPhysicalDevice() const {
  return physical_device_;
}

const VkPhysicalDevice VulkanDeviceContext::getPhysicalDeviceHandle() const {
  return physical_device_.getHandle();
}

VkFormat VulkanDeviceContext::findSupportedFormat(const std::vector<VkFormat>& candidates,
                                                  VkImageTiling tiling,
                                                  VkFormatFeatureFlags features) {
  // TODO: check props.bufferFeatures
  for (VkFormat format : candidates) {
    VkFormatProperties props = physical_device_.getFormatProperties(format);

    if (tiling == VK_IMAGE_TILING_LINEAR &&
        (props.linearTilingFeatures & features) == features) {
      return format;
    } else if (tiling == VK_IMAGE_TILING_OPTIMAL &&
               (props.optimalTilingFeatures & features) == features) {
      return format;
    }
  }

  THROW_RUNTIME_EX("Failed to find suitable image format.");
}

const bool VulkanDeviceContext::isPixelFormatSupported(PixelFormat pixel_format) const {
  VkFormat vk_format = pixel_format_to_vk_format(pixel_format);
  VkFormatProperties props = physical_device_.getFormatProperties(vk_format);
  return props.linearTilingFeatures != 0;
}

void VulkanDeviceContext::createResourceManager(const ShaderManager& shader_mgr) {
  resource_manager_ = std::make_unique<VulkanResourceManager>(*this, shader_mgr);
}

void VulkanDeviceContext::createCommandList() {
  command_executor_ = std::make_unique<VulkanCommandExecutor>(*this, *graphics_queue_);
  command_list_ = std::make_unique<CommandList>(*command_executor_);
}

}  // namespace gfx
