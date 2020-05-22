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

  void buildCreateInfos(const uint32_t num_attachments);

  void bind() const final;
  void compare() const final;

 private:
  void cleanupResourceBase() final;
  void makeEmpty() final;

  bool is_built;
  std::vector<VkPipelineColorBlendAttachmentState> color_blend_attachment_states_;
  VkPipelineColorBlendStateCreateInfo color_blend_state_ci_;
  VkPipelineDepthStencilStateCreateInfo depth_stencil_state_ci_;
  VkPipelineMultisampleStateCreateInfo multisample_state_ci_;

  // friend class ::gfx::VulkanResourceManager;
};

}  // namespace gfx
