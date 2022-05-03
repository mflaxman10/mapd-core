#pragma once

#include "GfxDriver/Resources/Pipeline.h"

#include <vulkan/vulkan.h>
#include <vector>

#include "GfxDriver/Pipeline/PipelineDescriptor.h"

namespace gfx {

class VulkanComputePipeline : public Pipeline {
 public:
  explicit VulkanComputePipeline(
      const DeviceContext& device_ctx,
      std::string_view resource_tracking_string,
      const Material* material,
      const std::vector<SpecializationMapEntry>& specializations,
      const std::vector<PushConstantRange>& push_constant_ranges);
  ~VulkanComputePipeline() override;

  ResourceHandle getResourceHandle() const final { return getPipelineHandle(0u); }
  ResourceHandle getPipelineHandle(const uint32_t specialization_id) const final;

  Type getType() const final { return Type::kCompute; }
  DynamicStateBits getDynamicStateBits() const final;

  ResourceHandle getLayout() const final;

  void create() final;
  void createSpecialization(const uint32_t specialiation_id,
                            const void* specialization_data,
                            const uint64_t data_size) final;

 private:
  std::map<uint32_t, VkPipeline> pipeline_map_;
  VkPipelineLayout pipeline_layout_;
  std::vector<VkSpecializationMapEntry> specialization_map_;
  uint64_t specialization_data_size_;
  std::vector<VkPushConstantRange> push_constants_;

  void cleanupResourceBase() final;
  void makeEmpty() final;

  void destroyPipelinesAndLayout();
};

}  // namespace gfx
