#pragma once

#include "GfxDriver/Resources/Pipeline.h"

#include <vulkan/vulkan.h>
#include <vector>

namespace gfx {

class VulkanPipeline : public Pipeline {
 public:
  explicit VulkanPipeline(const DeviceContext& device_ctx,
                          const PipelineDescriptor* pipeline_descriptor,
                          const Material* material,
                          const PrimitiveAssembly* primitive_assembly,
                          const IndirectDrawVertexBuffer* indirect_draw_vertex_buffer,
                          const IndirectDrawIndexBuffer* indirect_draw_index_buffer);
  ~VulkanPipeline() override;

  ResourceHandle getResourceHandle() const final {
    return reinterpret_cast<ResourceHandle>(pipeline_);
  }

  DynamicStateBits getDynamicStateBits() const final;

  VkPipelineLayout getLayout() const;

  void create(const RenderPass& render_pass_handle) final;

  void bind() const final;
  void compare() const final;

 private:
  VkPipeline pipeline_;
  VkPipelineLayout pipeline_layout_;

  void cleanupResourceBase() final;
  void makeEmpty() final;
};

}  // namespace gfx
