#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanPipelineDescriptor.h"

#include "Shared/Logger.h"

namespace gfx {

VulkanPipelineDescriptor::VulkanPipelineDescriptor() : is_built{false} {}

VulkanPipelineDescriptor::~VulkanPipelineDescriptor() {}

void VulkanPipelineDescriptor::buildCreateInfos(const uint32_t num_attachments) {
  // conversions from gfx enums to VK enums
  static constexpr std::array<VkCompareOp, 2> depth_func_to_vk = {
      VK_COMPARE_OP_LESS, VK_COMPARE_OP_GREATER_OR_EQUAL};
  static constexpr std::array<VkBlendFactor, 5> blend_func_to_vk = {
      VK_BLEND_FACTOR_ONE,
      VK_BLEND_FACTOR_ZERO,
      VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
      VK_BLEND_FACTOR_CONSTANT_ALPHA,
      VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA};
  static constexpr std::array<VkBlendOp, 2> blend_equation_to_vk = {VK_BLEND_OP_ADD,
                                                                    VK_BLEND_OP_MAX};
  static constexpr std::array<VkStencilOp, 3> stencil_op_to_vk = {
      VK_STENCIL_OP_KEEP, VK_STENCIL_OP_INVERT, VK_STENCIL_OP_ZERO};
  static constexpr std::array<VkCompareOp, 2> stencil_func_to_vk = {VK_COMPARE_OP_ALWAYS,
                                                                    VK_COMPARE_OP_EQUAL};

  // unless individual attachments mode is enabled (which I assume we won't be doing) the
  // number here must match the RenderPass but all the color_blend_attachment_states must
  // be identical
  color_blend_attachment_states_.resize(num_attachments, {});
  for (auto& color_blend_attachment_state : color_blend_attachment_states_) {
    color_blend_attachment_state.colorWriteMask =
        color_mask_ ? (VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                       VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT)
                    : 0U;
    color_blend_attachment_state.blendEnable = enable_blend_;
    color_blend_attachment_state.srcColorBlendFactor =
        blend_func_to_vk[static_cast<int>(blend_func_src_)];
    color_blend_attachment_state.dstColorBlendFactor =
        blend_func_to_vk[static_cast<int>(blend_func_dst_)];
    color_blend_attachment_state.colorBlendOp =
        blend_equation_to_vk[static_cast<int>(blend_equation_)];
    color_blend_attachment_state.srcAlphaBlendFactor =
        blend_func_to_vk[static_cast<int>(blend_func_src_)];
    color_blend_attachment_state.dstAlphaBlendFactor =
        blend_func_to_vk[static_cast<int>(blend_func_dst_)];
    color_blend_attachment_state.alphaBlendOp =
        blend_equation_to_vk[static_cast<int>(blend_equation_)];
  }

  color_blend_state_ci_ = {};
  color_blend_state_ci_.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
  color_blend_state_ci_.logicOpEnable = VK_FALSE;    // logic blend, not used
  color_blend_state_ci_.logicOp = VK_LOGIC_OP_COPY;  // logic blend, not used
  color_blend_state_ci_.attachmentCount = num_attachments;
  color_blend_state_ci_.pAttachments = color_blend_attachment_states_.data();
  color_blend_state_ci_.blendConstants[0] = blend_color_[0];  // unless dynamic?
  color_blend_state_ci_.blendConstants[1] = blend_color_[1];
  color_blend_state_ci_.blendConstants[2] = blend_color_[2];
  color_blend_state_ci_.blendConstants[3] = blend_color_[3];

  VkStencilOpState stencil_op_state = {};
  stencil_op_state.failOp = stencil_op_to_vk[static_cast<int>(stencil_op_sfail_)];
  stencil_op_state.passOp = stencil_op_to_vk[static_cast<int>(stencil_op_dppass_)];
  stencil_op_state.depthFailOp = stencil_op_to_vk[static_cast<int>(stencil_op_dpfail_)];
  stencil_op_state.compareOp = stencil_func_to_vk[static_cast<int>(stencil_func_)];
  stencil_op_state.compareMask = stencil_func_mask_;
  stencil_op_state.writeMask = stencil_mask_;
  stencil_op_state.reference = stencil_func_ref_;

  depth_stencil_state_ci_ = {};
  depth_stencil_state_ci_.sType =
      VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
  depth_stencil_state_ci_.depthTestEnable = enable_depth_test_;
  depth_stencil_state_ci_.depthWriteEnable = depth_mask_;
  depth_stencil_state_ci_.depthCompareOp =
      depth_func_to_vk[static_cast<int>(depth_func_)];
  depth_stencil_state_ci_.depthBoundsTestEnable = VK_FALSE;  // default
  depth_stencil_state_ci_.minDepthBounds = 0.0f;             // default
  depth_stencil_state_ci_.maxDepthBounds = 1.0f;             // default
  depth_stencil_state_ci_.stencilTestEnable = enable_stencil_test_;
  depth_stencil_state_ci_.front = stencil_op_state;
  depth_stencil_state_ci_.back = stencil_op_state;

  multisample_state_ci_ = {};
  multisample_state_ci_.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
  multisample_state_ci_.rasterizationSamples =
      enable_multisample_ ? VK_SAMPLE_COUNT_4_BIT : VK_SAMPLE_COUNT_1_BIT;
  multisample_state_ci_.sampleShadingEnable = VK_FALSE;
  multisample_state_ci_.minSampleShading = VK_FALSE;
  multisample_state_ci_.pSampleMask = nullptr;  // enable all samples
  multisample_state_ci_.alphaToCoverageEnable = VK_FALSE;
  multisample_state_ci_.alphaToOneEnable = VK_FALSE;

  // Not yet handled:
  //   enable_program_point_size (no equivalent, always on in Vulkan, size must be >= 1.0)
  //   point_sprite_coord_origin (no equivalent, hopefully defaults to lower-left anyway)

  is_built = true;
}

const VkPipelineColorBlendStateCreateInfo*
VulkanPipelineDescriptor::getColorBlendStateCI() const {
  CHECK(is_built);
  return &color_blend_state_ci_;
}

const VkPipelineDepthStencilStateCreateInfo*
VulkanPipelineDescriptor::getDepthStencilStateCI() const {
  CHECK(is_built);
  return &depth_stencil_state_ci_;
}

const VkPipelineMultisampleStateCreateInfo*
VulkanPipelineDescriptor::getMultisampleStateCI() const {
  CHECK(is_built);
  return &multisample_state_ci_;
}

}  // namespace gfx
