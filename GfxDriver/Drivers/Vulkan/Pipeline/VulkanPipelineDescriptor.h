#pragma once

#include "GfxDriver/Pipeline/PipelineDescriptor.h"

#include <vulkan/vulkan.h>
#include <vector>

namespace gfx {

class VulkanPipelineDescriptor : public PipelineDescriptor {
 public:
  VulkanPipelineDescriptor();
  ~VulkanPipelineDescriptor() final;

  void buildCreateInfos(const uint32_t num_attachments);

  const VkPipelineColorBlendStateCreateInfo* getColorBlendStateCI() const;
  const VkPipelineDepthStencilStateCreateInfo* getDepthStencilStateCI() const;
  const VkPipelineMultisampleStateCreateInfo* getMultisampleStateCI() const;

 private:
  bool is_built;
  std::vector<VkPipelineColorBlendAttachmentState> color_blend_attachment_states_;
  VkPipelineColorBlendStateCreateInfo color_blend_state_ci_;
  VkPipelineDepthStencilStateCreateInfo depth_stencil_state_ci_;
  VkPipelineMultisampleStateCreateInfo multisample_state_ci_;
};

}  // namespace gfx
