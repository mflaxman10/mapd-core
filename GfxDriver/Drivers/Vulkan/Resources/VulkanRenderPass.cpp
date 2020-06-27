#include "GfxDriver/Drivers/Vulkan/Resources/VulkanRenderPass.h"

#include <set>

#include "GfxDriver/Drivers/Vulkan/Resources/Utils.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"

namespace gfx {

// TODO:
// - VkAttachmentDescription LOAD_OP_CLEAR to auto-clear attachments
// - SubpassDependencies

// struct VkSubpassDependency {
//     uint32_t                srcSubpass;
//     uint32_t                dstSubpass;
//     VkPipelineStageFlags    srcStageMask;
//     VkPipelineStageFlags    dstStageMask;
//     VkAccessFlags           srcAccessMask;
//     VkAccessFlags           dstAccessMask;
//     VkDependencyFlags       dependencyFlags;
// };

namespace {
struct SubpassData {
  std::vector<VkAttachmentReference> color_attachments;
  VkAttachmentReference depth_stencil_attachment;
  std::vector<VkAttachmentReference> input_attachments;
  std::vector<uint32_t> preserve_attachments;
};
}  // namespace

VulkanRenderPass::VulkanRenderPass(
    const DeviceContext& device_ctx,
    const AttachmentManager& attachment_mgr,
    const std::vector<SubpassDescriptor>& subpass_descriptors)
    : RenderPass(device_ctx), vk_render_pass_{VK_NULL_HANDLE}, num_subpasses_{0} {
  // attachment descs for renderpass createinfo
  std::vector<VkAttachmentDescription> vk_attachment_descs;
  // attachment refs for subpasses
  std::vector<VkAttachmentReference> vk_color_refs;
  VkAttachmentReference vk_depth_stencil_ref = {};
  bool have_depth_stencil = false;

  // Create VkAttachmentDescriptors for each attachment
  // Create VkAttachmentReferences for all attachments to use with subpasses
  // Fill attachment index set to use for preserve attachment init
  auto layout = attachment_mgr.getLayout();
  vk_attachment_descs.reserve(layout.attachments.size());
  std::set<uint32_t> attachment_id_set;
  uint32_t current_index = 0;
  for (auto const& item : layout.attachments) {
    VkAttachmentDescription vk_desc = {};
    vk_desc.flags = 0;  // optional - alias bit
    vk_desc.format = pixel_format_to_vk_format(item.format);
    vk_desc.samples = num_samples_to_vk_sample_flag_bits(item.num_samples);
    if (attachment_mgr.isColorAttachment(item.bind_point)) {
      // TODO: VK_ATTACHMENT_LOAD_OP_CLEAR support
      vk_desc.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
      vk_desc.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
      vk_desc.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
      vk_desc.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

      VkAttachmentReference ref = {};
      ref.attachment = current_index;
      ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
      vk_color_refs.push_back(ref);
    } else {
      CHECK_EQ(have_depth_stencil, false)
          << "Only one depth / stencil attachment supported";
      // TODO: VK_ATTACHMENT_LOAD_OP_CLEAR support
      vk_desc.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
      vk_desc.stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE;
      // TODO: stencil vs depth+stencil
      vk_desc.initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
      vk_desc.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

      vk_depth_stencil_ref.attachment = current_index;
      vk_depth_stencil_ref.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
      have_depth_stencil = true;
    }

    bind_point_to_attachment_map_[item.bind_point] = current_index;

    vk_attachment_descs.push_back(vk_desc);
    attachment_id_set.insert(current_index);
    current_index++;
  }

  // Build SubpassDescriptions
  uint32_t num_subpasses = subpass_descriptors.empty() ? 1 : subpass_descriptors.size();
  std::vector<VkSubpassDescription> vk_subpass_descs;
  vk_subpass_descs.reserve(num_subpasses);
  std::vector<SubpassData> subpass_data(num_subpasses);

  if (subpass_descriptors.empty()) {
    // No subpass specified so use all attachments for required subpass 0
    VkSubpassDescription desc = {};
    desc.colorAttachmentCount = vk_color_refs.size();
    desc.pColorAttachments = vk_color_refs.data();
    if (have_depth_stencil) {
      desc.pDepthStencilAttachment = &vk_depth_stencil_ref;
    }
    vk_subpass_descs.push_back(desc);
  } else {
    // Iterate subpasses building SubpassData to hold temp vectors
    // and create VkSubpassDescriptions
    for (uint32_t i = 0; i < num_subpasses; ++i) {
      auto const& subpass = subpass_descriptors[i];
      auto& data = subpass_data[i];
      // Loop over subpass attachments building references and updating
      // unused attachments set needed to populate pPreserveAttachments
      auto unused_attachments = attachment_id_set;
      for (auto const& attachment : subpass.attachments) {
        auto attachment_index = bind_point_to_attachment_map_.at(attachment);
        if (attachment_mgr.isColorAttachment(attachment)) {
          VkAttachmentReference ref = {};
          ref.attachment = attachment_index;
          ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
          data.color_attachments.push_back(ref);
        } else {
          data.depth_stencil_attachment = vk_depth_stencil_ref;
        }
        unused_attachments.erase(attachment_index);
      }

      // Input attachments
      for (auto const& input_attachment : subpass_descriptors[i].input_attachments) {
        VkAttachmentReference input_ref = {};
        input_ref.attachment = bind_point_to_attachment_map_[input_attachment];
        input_ref.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        data.input_attachments.push_back(input_ref);
      }

      // Populate VkSubpassDescription and add to vector
      VkSubpassDescription desc = {};
      desc.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
      if (!data.color_attachments.empty()) {
        desc.colorAttachmentCount = data.color_attachments.size();
        desc.pColorAttachments = data.color_attachments.data();
      }
      if (!unused_attachments.empty()) {
        data.preserve_attachments =
            std::vector<uint32_t>(unused_attachments.begin(), unused_attachments.end());
        desc.preserveAttachmentCount = data.preserve_attachments.size();
        desc.pPreserveAttachments = data.preserve_attachments.data();
      }
      if (!data.input_attachments.empty()) {
        desc.inputAttachmentCount = data.input_attachments.size();
        desc.pInputAttachments = data.input_attachments.data();
      }
      vk_subpass_descs.push_back(desc);
    }
  }

  // Create VkRenderPass
  VkRenderPassCreateInfo render_pass_ci = {};
  render_pass_ci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
  render_pass_ci.flags = 0;  // reserved
  render_pass_ci.attachmentCount = vk_attachment_descs.size();
  render_pass_ci.pAttachments = vk_attachment_descs.data();
  render_pass_ci.subpassCount = vk_subpass_descs.size();
  render_pass_ci.pSubpasses = vk_subpass_descs.data();
  render_pass_ci.dependencyCount = 0;      // TODO
  render_pass_ci.pDependencies = nullptr;  // TODO

  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());
  auto result = vkCreateRenderPass(
      vk_device.getHandle(), &render_pass_ci, nullptr, &vk_render_pass_);
  CHECK_VKRESULT(result, "Failed to create VkRenderPass");
}

VulkanRenderPass::~VulkanRenderPass() {
  cleanupResourceBase();
}

void VulkanRenderPass::cleanupResourceBase() {
  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());

  if (vk_render_pass_ != VK_NULL_HANDLE) {
    vkDestroyRenderPass(vk_device.getHandle(), vk_render_pass_, nullptr);
  }
  makeEmpty();
}

void VulkanRenderPass::makeEmpty() {
  vk_render_pass_ = VK_NULL_HANDLE;
  num_subpasses_ = 0;
  bind_point_to_attachment_map_.clear();
}

}  // namespace gfx
