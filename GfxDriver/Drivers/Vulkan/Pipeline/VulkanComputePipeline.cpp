#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanComputePipeline.h"

#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanMaterial.h"
#include "GfxDriver/Drivers/Vulkan/Resources/Utils.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "Logger/Logger.h"

namespace gfx {

VulkanComputePipeline::VulkanComputePipeline(
    const DeviceContext& device_ctx,
    std::string_view resource_tracking_string,
    const Material* material,
    const std::vector<SpecializationMapEntry>& specializations,
    const std::vector<PushConstantRange>& push_constant_ranges)
    : Pipeline(device_ctx, resource_tracking_string, nullptr, material, nullptr)
    , pipeline_layout_{VK_NULL_HANDLE}
    , specialization_data_size_{0ull} {
  // Convert specialization map to Vulkan structs
  if (!specializations.empty()) {
    uint64_t max_offset_plus_size = 0ull;
    for (auto const& spec : specializations) {
      VkSpecializationMapEntry new_entry = {};
      new_entry.constantID = spec.constant_id;
      new_entry.offset = spec.offset;
      new_entry.size = spec.size;
      specialization_map_.push_back(new_entry);

      // track the maximum offset + size for validating data size during specialization
      uint64_t offset_plus_size = spec.offset + spec.size;
      if (offset_plus_size > max_offset_plus_size) {
        max_offset_plus_size = offset_plus_size;
      }
    }
    specialization_data_size_ = max_offset_plus_size;
  }

  // Convert push constant ranges to Vulkan structs
  for (auto const& range : push_constant_ranges) {
    VkPushConstantRange vk_range = {};
    vk_range.stageFlags = shader_stage_bits_to_vk_shader_stage_flag(range.shader_stages);
    vk_range.offset = range.offset;
    vk_range.size = range.size;
    push_constants_.push_back(vk_range);
  }
}

VulkanComputePipeline::~VulkanComputePipeline() {
  cleanupResource();
}

ResourceHandle VulkanComputePipeline::getPipelineHandle(
    const uint32_t specialization_id) const {
  if (!pipeline_map_.empty()) {
    try {
      return reinterpret_cast<ResourceHandle>(pipeline_map_.at(specialization_id));
    } catch (std::out_of_range& err) {
      THROW_RUNTIME_EX("Compute pipeline specialization " +
                       std::to_string(specialization_id) + " out of range");
    }
  }
  return 0u;  // should be VK_NULL_HANDLE once 1.2.198 lands, but this works fine
}

Pipeline::DynamicStateBits VulkanComputePipeline::getDynamicStateBits() const {
  return DynamicStateBits::kAll;
}

ResourceHandle VulkanComputePipeline::getLayout() const {
  return reinterpret_cast<ResourceHandle>(pipeline_layout_);
}

void VulkanComputePipeline::cleanupResourceBase() {
  destroyPipelinesAndLayout();
}

void VulkanComputePipeline::makeEmpty() {}

void VulkanComputePipeline::destroyPipelinesAndLayout() {
  // get device
  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());

  // destroy existing pipeline
  for (auto& map_entry : pipeline_map_) {
    if (map_entry.second != VK_NULL_HANDLE) {
      vkDestroyPipeline(vk_device.getHandle(), map_entry.second, nullptr);
      map_entry.second = VK_NULL_HANDLE;
    }
  }
  pipeline_map_.clear();

  // destroy existing layout
  if (pipeline_layout_ != VK_NULL_HANDLE) {
    vkDestroyPipelineLayout(vk_device.getHandle(), pipeline_layout_, nullptr);
    pipeline_layout_ = VK_NULL_HANDLE;
  }
}

void VulkanComputePipeline::create() {
  // Destroy all pipelines and the layout
  destroyPipelinesAndLayout();

  // Create new default pipeline and add to map
  createSpecialization(0u, nullptr, 0u);
}

void VulkanComputePipeline::createSpecialization(const uint32_t specialization_id,
                                                 const void* specialization_data,
                                                 const uint64_t data_size) {
  // get device
  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());

  // destroy existing pipeline if present
  if (pipeline_map_.count(specialization_id) > 0 &&
      pipeline_map_[specialization_id] != VK_NULL_HANDLE) {
    vkDestroyPipeline(vk_device.getHandle(), pipeline_map_[specialization_id], nullptr);
    pipeline_map_[specialization_id] = VK_NULL_HANDLE;
  }

  // get material
  auto const* vk_material = static_cast<const VulkanMaterial*>(material_);

  // get the compute shader
  auto const vk_shader_module_comp = vk_material->getShaderModule(ShaderStage::kCompute);
  CHECK(vk_shader_module_comp) << "Material does not have a Compute Shader";

  // create pipeline layout
  if (pipeline_layout_ == VK_NULL_HANDLE) {
    // define pipeline layout
    VkPipelineLayoutCreateInfo pipeline_layout_ci = {};
    pipeline_layout_ci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipeline_layout_ci.setLayoutCount = 1;

    // get descriptor set layout
    auto vk_descriptor_set_layout = vk_material->getDescriptorSetLayout();
    pipeline_layout_ci.pSetLayouts = &vk_descriptor_set_layout;

    // push constants
    pipeline_layout_ci.pushConstantRangeCount = push_constants_.size();
    pipeline_layout_ci.pPushConstantRanges = push_constants_.data();

    CHECK_VKRESULT(
        vkCreatePipelineLayout(
            vk_device.getHandle(), &pipeline_layout_ci, NULL, &pipeline_layout_),
        "creating Compute Pipeline Layout");

    vk_device.nameVulkanObject(
        VK_OBJECT_TYPE_PIPELINE_LAYOUT, pipeline_layout_, getTrackingData().origin);
  }

  // create shader stage
  VkPipelineShaderStageCreateInfo shader_stage_ci = {};

  shader_stage_ci.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  shader_stage_ci.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  shader_stage_ci.module = vk_shader_module_comp;
  shader_stage_ci.pName = vk_material->getEntryPoint(ShaderStage::kCompute);

  // handle specialization constants
  VkSpecializationInfo spec_info = {};
  if (specialization_data) {
    CHECK(!specialization_map_.empty());
    CHECK_EQ(data_size, specialization_data_size_);
    spec_info.pMapEntries = specialization_map_.data();
    spec_info.mapEntryCount = specialization_map_.size();
    spec_info.pData = specialization_data;
    spec_info.dataSize = data_size;
    shader_stage_ci.pSpecializationInfo = &spec_info;
  }

  // define pipeline
  VkComputePipelineCreateInfo pipeline_ci = {};
  pipeline_ci.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_ci.stage = shader_stage_ci;
  pipeline_ci.layout = pipeline_layout_;

  // create pipeline
  VkPipeline new_pipeline = VK_NULL_HANDLE;
  CHECK_VKRESULT(
      vkCreateComputePipelines(
          vk_device.getHandle(), VK_NULL_HANDLE, 1, &pipeline_ci, nullptr, &new_pipeline),
      "creating Compute Pipeline");

  // Add it to the map
  auto [itr, did_insert] =
      pipeline_map_.insert_or_assign(specialization_id, new_pipeline);

  // Ensure it was added, otherwise destroy it and throw
  if (!did_insert || itr == pipeline_map_.end()) {
    vkDestroyPipeline(vk_device.getHandle(), new_pipeline, nullptr);
    THROW_RUNTIME_EX("Failed to insert pipeline into pipeline map");
  }

  vk_device.nameVulkanObject(
      VK_OBJECT_TYPE_PIPELINE,
      new_pipeline,
      getTrackingData().origin + "(" + std::to_string(specialization_id) + ")");

  setUsable();
}

}  // namespace gfx
