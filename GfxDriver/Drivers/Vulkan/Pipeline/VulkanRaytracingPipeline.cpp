#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanRaytracingPipeline.h"

#include "GfxDriver/Drivers/Vulkan/Pipeline/Utils.h"
#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanMaterial.h"
#include "GfxDriver/Drivers/Vulkan/Resources/Utils.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanShaderModule.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanPhysicalDevice.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"

namespace gfx {

VulkanRaytracingPipeline::VulkanRaytracingPipeline(
    const DeviceContext& device_ctx,
    std::string_view resource_tracking_string,
    const Material& material,
    const PushConstantRanges& push_constant_ranges)
    : RaytracingPipeline(device_ctx, resource_tracking_string, material)
    , pipeline_mgr_{std::make_unique<VulkanPipelineManager>(
          device_ctx,
          resource_tracking_string,
          std::vector<SpecializationMapEntry>{},
          push_constant_ranges)}
    , pipeline_layout_{VK_NULL_HANDLE} {}

VulkanRaytracingPipeline::~VulkanRaytracingPipeline() {
  cleanupResource();
}

ResourceHandle VulkanRaytracingPipeline::getPipelineHandle(
    const uint32_t specialization_id) const {
  return reinterpret_cast<ResourceHandle>(
      pipeline_mgr_->getPipelineHandle(specialization_id));
}

ResourceHandle VulkanRaytracingPipeline::getLayout() const {
  return reinterpret_cast<ResourceHandle>(pipeline_layout_);
}

void VulkanRaytracingPipeline::cleanupResourceBase() {
  pipeline_mgr_->destroyPipelines();
  if (pipeline_layout_ != VK_NULL_HANDLE) {
    vkDestroyPipelineLayout(
        static_cast<const VulkanDeviceContext&>(getDeviceContext()).getHandle(),
        pipeline_layout_,
        nullptr);
    pipeline_layout_ = VK_NULL_HANDLE;
  }
}

void VulkanRaytracingPipeline::makeEmpty() {}

void VulkanRaytracingPipeline::create(uint32_t max_ray_recursion_depth) {
  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());
  auto const& vk_material = static_cast<const VulkanMaterial&>(material_);
  VkResult result = VK_SUCCESS;

  // Destroy all pipelines and the layout
  cleanupResourceBase();

  //
  // pipeline layout
  //

  VkDescriptorSetLayout vk_descriptor_set_layout = vk_material.getDescriptorSetLayout();

  VkPipelineLayoutCreateInfo pipeline_layout_ci = {};
  pipeline_layout_ci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_ci.setLayoutCount = 1;
  pipeline_layout_ci.pSetLayouts = &vk_descriptor_set_layout;
  auto push_constant_ranges =
      push_constant_ranges_to_vk_push_constant_ranges(push_constant_ranges_);
  pipeline_layout_ci.pushConstantRangeCount = push_constant_ranges.size();
  pipeline_layout_ci.pPushConstantRanges = push_constant_ranges.data();

  result = vkCreatePipelineLayout(
      vk_device.getHandle(), &pipeline_layout_ci, nullptr, &pipeline_layout_);
  CHECK_VKRESULT(result, "creating PipelineLayout");

  // name it
  vk_device.nameVulkanObject(
      VK_OBJECT_TYPE_PIPELINE_LAYOUT, pipeline_layout_, getTrackingData().origin);

  //
  // Iterate ShaderModules and build ShaderGroup infos
  //
  // ShaderBindingTables (SBTs) are tables of shader 'handles' stored in a buffer
  // The traceRays command requires a SBT for each general ray interaction:
  // raygen (root shader), miss, hit (any or closest), and callable
  // The RaytracingPipeline maps VkShaderModule handles within the pipeline
  // to ShaderGroups, each of which stores an index into the shader modules for each
  // of the parts of ray traversal: general (generation / miss), any hit and closest hit
  // processing, and intersection processing for AABB data
  // Note that shaders emitting rays can specify offsets into the SBT and alter
  // the miss shader index to facilitate having different behaviors per ray "type".
  //
  // The Vulkan API provides a lot of flexibility here, but we keep things very
  // simple for now, with a 1 to 1 mapping of ShaderModules to ShaderGroups
  std::vector<VkPipelineShaderStageCreateInfo> shader_stage_cis;

  auto const& shader_modules = vk_material.getShaderModuleMap();
  bool found_raygen_shader = false;
  for (auto const& [shader_stage, shader_module] : shader_modules) {
    // ShaderStage
    VkPipelineShaderStageCreateInfo shader_stage_ci = {};
    shader_stage_ci.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    shader_stage_ci.stage = shader_stage_to_vk_shader_stage_flag(shader_stage);
    shader_stage_ci.module =
        reinterpret_cast<VkShaderModule>(shader_module->getResourceHandle());
    shader_stage_ci.pName = shader_module->getEntryPoint();
    shader_stage_cis.push_back(shader_stage_ci);

    // ShaderGroup
    VkRayTracingShaderGroupCreateInfoKHR group{};
    ShaderGroup::Type type{};
    group.sType = VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR;
    group.generalShader = VK_SHADER_UNUSED_KHR;
    group.closestHitShader = VK_SHADER_UNUSED_KHR;
    group.anyHitShader = VK_SHADER_UNUSED_KHR;
    group.intersectionShader = VK_SHADER_UNUSED_KHR;
    uint32_t stage_index = shader_stage_cis.size() - 1;
    switch (shader_stage) {
      case ShaderStage::kRayGen:
        found_raygen_shader = true;
        [[fallthrough]];
      case ShaderStage::kMiss:
        group.type = VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR;
        group.generalShader = stage_index;
        type = ShaderGroup::Type::kGeneral;
        break;
      case ShaderStage::kClosestHit:
        group.type = VK_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP_KHR;
        // TODO(scb): Procedural hit group (AABB geometries)
        // group.type = VK_RAY_TRACING_SHADER_GROUP_TYPE_PROCEDURAL_HIT_GROUP_KHR;
        group.closestHitShader = stage_index;
        type = ShaderGroup::Type::kClosestHit;
        break;
      case ShaderStage::kAnyHit:
        group.type = VK_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP_KHR;
        // TODO(scb): Procedural hit group (AABB geometries)
        // group.type = VK_RAY_TRACING_SHADER_GROUP_TYPE_PROCEDURAL_HIT_GROUP_KHR;
        group.anyHitShader = stage_index;
        type = ShaderGroup::Type::kAnyHit;
        break;
      case ShaderStage::kIntersection:
        group.type = VK_RAY_TRACING_SHADER_GROUP_TYPE_PROCEDURAL_HIT_GROUP_KHR;
        group.intersectionShader = stage_index;
        type = ShaderGroup::Type::kIntersection;
        break;
      default:
        CHECK(false) << "Unsupported shader stage: " << to_string(shader_stage);
    }
    vk_shader_groups_.push_back(group);
    shader_groups_.emplace_back(ShaderGroup(type, shader_stage));
  }

  // Ensure we at least have a raygen shader
  // TODO(scb): we may want to enforce presence of at least 1 other stage
  CHECK(found_raygen_shader) << "A raygen shader is required";

  // define pipeline
  VkRayTracingPipelineCreateInfoKHR pipeline_ci{};
  pipeline_ci.sType = VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR;
  pipeline_ci.stageCount = static_cast<uint32_t>(shader_stage_cis.size());
  pipeline_ci.pStages = shader_stage_cis.data();
  pipeline_ci.groupCount = static_cast<uint32_t>(vk_shader_groups_.size());
  pipeline_ci.pGroups = vk_shader_groups_.data();
  pipeline_ci.maxPipelineRayRecursionDepth = max_ray_recursion_depth;
  pipeline_ci.layout = pipeline_layout_;

  // create pipeline
  auto const& device_funcs = vk_device.getFunctions();
  VkPipeline new_pipeline = VK_NULL_HANDLE;
  result = device_funcs.vkCreateRayTracingPipelinesKHR(vk_device.getHandle(),
                                                       VK_NULL_HANDLE,
                                                       VK_NULL_HANDLE,
                                                       1,
                                                       &pipeline_ci,
                                                       nullptr,
                                                       &new_pipeline);

  if (result != VK_SUCCESS) {
    vkDestroyPipelineLayout(vk_device.getHandle(), pipeline_layout_, nullptr);
    pipeline_layout_ = VK_NULL_HANDLE;
    CHECK_VKRESULT(result, "creating Raytracing Pipeline");
  }

  // Add it to the map
  pipeline_mgr_->insertPipeline(0u, new_pipeline);

  // name it
  vk_device.nameVulkanObject(
      VK_OBJECT_TYPE_PIPELINE, new_pipeline, getTrackingData().origin);

  // Mark usable (required for correct destruction)
  setUsable();

  // Get shader group handles, which ShaderBindingTable uses to retrieve the
  // required DeviceAddresses for passing to the traceRays command
  auto const handle_size = vk_device.getLimits().shader_group_handle_size;
  uint32_t num_groups = shader_groups_.size();

  // All handles could be retrieved via a single call, but grabbing each individual handle
  // simplifies storing the handle data in the ShaderGroup struct
  for (uint32_t i = 0; i < num_groups; ++i) {
    shader_groups_[i].handle_data.resize(handle_size);
    CHECK_VKRESULT(device_funcs.vkGetRayTracingShaderGroupHandlesKHR(
                       vk_device.getHandle(),
                       new_pipeline,
                       i,
                       1,
                       handle_size,
                       shader_groups_[i].handle_data.data()),
                   "getting shader group handles");
  }
}

const std::vector<RaytracingPipeline::ShaderGroup>&
VulkanRaytracingPipeline::getShaderGroups() const {
  CHECK(isUsable()) << "create must be called before accessing ShaderGroups";
  return shader_groups_;
}

}  // namespace gfx
