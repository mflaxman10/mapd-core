#pragma once

#include "GfxDriver/Pipeline/Pipeline.h"

#include <vector>

#include <vulkan/vulkan.h>

#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanPipelineManager.h"

namespace gfx {

class VulkanComputePipeline : public ComputePipeline {
 public:
  explicit VulkanComputePipeline(
      const DeviceContext& device_ctx,
      std::string_view resource_tracking_string,
      const Material& material,
      const std::vector<SpecializationMapEntry>& specializations,
      const PushConstantRanges& push_constant_ranges);
  ~VulkanComputePipeline() override;

  ResourceHandle getPipelineHandle(const uint32_t specialization_id) const final;
  ResourceHandle getLayout() const final;

  void create() final;
  void createSpecialization(const uint32_t specialiation_id,
                            const void* specialization_data,
                            const uint64_t data_size) final;

 private:
  std::unique_ptr<VulkanPipelineManager> pipeline_mgr_;
  VkPipelineLayout pipeline_layout_;

  void cleanupResourceBase() final;
  void makeEmpty() final;
};

}  // namespace gfx
