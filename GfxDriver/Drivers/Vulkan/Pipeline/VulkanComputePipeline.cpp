#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanComputePipeline.h"

#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanMaterial.h"
#include "GfxDriver/Drivers/Vulkan/Resources/Utils.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "Logger/Logger.h"

namespace gfx {

VulkanComputePipeline::VulkanComputePipeline(const DeviceContext& device_ctx,
                                             std::string_view resource_tracking_string,
                                             const Material* material)
    : Pipeline(device_ctx, resource_tracking_string, nullptr, material, nullptr)
    , pipeline_{VK_NULL_HANDLE}
    , pipeline_layout_{VK_NULL_HANDLE} {}

VulkanComputePipeline::~VulkanComputePipeline() {
  cleanupResource();
}

Pipeline::DynamicStateBits VulkanComputePipeline::getDynamicStateBits() const {
  return DynamicStateBits::kAll;
}

ResourceHandle VulkanComputePipeline::getLayout() const {
  return reinterpret_cast<ResourceHandle>(pipeline_layout_);
}

void VulkanComputePipeline::cleanupResourceBase() {
  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());

  if (pipeline_ != VK_NULL_HANDLE) {
    vkDestroyPipeline(vk_device.getHandle(), pipeline_, nullptr);
    pipeline_ = VK_NULL_HANDLE;
  }
  if (pipeline_layout_ != VK_NULL_HANDLE) {
    vkDestroyPipelineLayout(vk_device.getHandle(), pipeline_layout_, nullptr);
    pipeline_layout_ = VK_NULL_HANDLE;
  }

  makeEmpty();
}

void VulkanComputePipeline::makeEmpty() {}

void VulkanComputePipeline::create() {
  // get device
  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());

  // destroy existing pipeline
  if (pipeline_ != VK_NULL_HANDLE) {
    vkDestroyPipeline(vk_device.getHandle(), pipeline_, nullptr);
    pipeline_ = VK_NULL_HANDLE;
  }

  // destroy existing layout
  if (pipeline_layout_ != VK_NULL_HANDLE) {
    vkDestroyPipelineLayout(vk_device.getHandle(), pipeline_layout_, nullptr);
    pipeline_layout_ = VK_NULL_HANDLE;
  }

  VkResult result = VK_SUCCESS;

  // get material
  auto const* vk_material = static_cast<const VulkanMaterial*>(material_);

  // get the compute shader
  auto const vk_shader_module_comp = vk_material->getShaderModule(ShaderStage::kCompute);
  CHECK(vk_shader_module_comp) << "Material does not have a Compute Shader";

  // create shader stage
  VkPipelineShaderStageCreateInfo shader_stage_ci = {};
  shader_stage_ci.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  shader_stage_ci.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  shader_stage_ci.module = vk_shader_module_comp;
  shader_stage_ci.pName = vk_material->getEntryPoint(ShaderStage::kCompute);

  // get descriptor set layout
  VkDescriptorSetLayout vk_descriptor_set_layout = vk_material->getDescriptorSetLayout();

  // define pipeline layout
  VkPipelineLayoutCreateInfo pipelineLayoutCreateInfo = {};
  pipelineLayoutCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipelineLayoutCreateInfo.setLayoutCount = 1;
  pipelineLayoutCreateInfo.pSetLayouts = &vk_descriptor_set_layout;

  // create pipeline layout
  result = vkCreatePipelineLayout(
      vk_device.getHandle(), &pipelineLayoutCreateInfo, NULL, &pipeline_layout_);
  CHECK_VKRESULT(result, "creating Compute Pipeline Layout");

  // define pipeline
  VkComputePipelineCreateInfo pipeline_ci = {};
  pipeline_ci.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_ci.stage = shader_stage_ci;
  pipeline_ci.layout = pipeline_layout_;

  // create pipeline
  result = vkCreateComputePipelines(
      vk_device.getHandle(), VK_NULL_HANDLE, 1, &pipeline_ci, nullptr, &pipeline_);

  if (result != VK_SUCCESS) {
    vkDestroyPipelineLayout(vk_device.getHandle(), pipeline_layout_, nullptr);
    pipeline_layout_ = VK_NULL_HANDLE;
    CHECK_VKRESULT(result, "creating Compute Pipeline");
  }

  // name them
  vk_device.nameVulkanObject(
      VK_OBJECT_TYPE_PIPELINE_LAYOUT, pipeline_layout_, getTrackingData().origin);
  vk_device.nameVulkanObject(
      VK_OBJECT_TYPE_PIPELINE, pipeline_, getTrackingData().origin);

  // done
  setUsable();
}

}  // namespace gfx
