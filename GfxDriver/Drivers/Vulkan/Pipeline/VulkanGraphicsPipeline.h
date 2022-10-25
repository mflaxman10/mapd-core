#pragma once

#include "GfxDriver/Resources/Pipeline.h"

#include <vulkan/vulkan.h>
#include <vector>

namespace gfx {

class VulkanGraphicsPipeline : public GraphicsPipeline {
 public:
  explicit VulkanGraphicsPipeline(const DeviceContext& device_ctx,
                                  std::string_view resource_tracking_string,
                                  const Material& material,
                                  const PipelineDescriptor& pipeline_descriptor,
                                  const PrimitiveAssembly* primitive_assembly);
  ~VulkanGraphicsPipeline() override;

  ResourceHandle getResourceHandle() const final {
    return reinterpret_cast<ResourceHandle>(pipeline_);
  }
  ResourceHandle getPipelineHandle(uint32_t specialization_id) const final {
    // Allowing this method to be called with 0u simplifies generic usages
    // such as VulkanCommandExecutor::bindPipeline
    CHECK_EQ(specialization_id, 0u)
        << "Specialization unsupported for graphics pipelines";
    return reinterpret_cast<ResourceHandle>(pipeline_);
  }

  DynamicStateBits getDynamicStateBits() const final;
  ResourceHandle getLayout() const final;
  void create(const RenderPass& render_pass_handle) final;

 private:
  VkPipeline pipeline_;
  VkPipelineLayout pipeline_layout_;

  void cleanupResourceBase() final;
  void makeEmpty() final;
};

}  // namespace gfx
