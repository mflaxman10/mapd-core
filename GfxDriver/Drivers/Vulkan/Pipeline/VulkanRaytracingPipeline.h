#pragma once

#include "GfxDriver/Pipeline/Pipeline.h"

#include <vulkan/vulkan.h>

#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanPipelineManager.h"

namespace gfx {

//
// VulkanRaytracingPipeline
//
// Compiles and packages all the shaders that may be invoked by a VkTraceRaysKHR command
// (primary and secondary rays). Handles to these shaders can be retrieved once create has
// been called for use in ShaderBindingTable buffers
class VulkanRaytracingPipeline : public RaytracingPipeline {
 public:
  explicit VulkanRaytracingPipeline(const DeviceContext& device_ctx,
                                    std::string_view resource_tracking_string,
                                    const Material& material,
                                    const PushConstantRanges& push_constant_ranges);
  ~VulkanRaytracingPipeline() override;

  ResourceHandle getPipelineHandle(const uint32_t specialization_id) const final;
  ResourceHandle getLayout() const final;

  void create() final;

  // Shader Groups
  uint32_t getNumShaderGroups() const final { return shader_groups_.size(); }
  const std::vector<ShaderGroupHandle>& getShaderGroupHandles() const final {
    return shader_group_handles_;
  }

 private:
  std::unique_ptr<VulkanPipelineManager> pipeline_mgr_;
  VkPipelineLayout pipeline_layout_;
  PushConstantRanges push_constant_ranges_;
  std::vector<VkRayTracingShaderGroupCreateInfoKHR> shader_groups_;
  std::vector<ShaderGroupHandle> shader_group_handles_;

  void cleanupResourceBase() final;
  void makeEmpty() final;
};

}  // namespace gfx
