#include "GfxDriver/Drivers/Vulkan/Resources/VulkanRenderPass.h"

#include <map>
#include <set>

#include "GfxDriver/Drivers/Vulkan/Resources/Utils.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanResourceManager.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2d.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"

namespace gfx {

// TODO:
// - VkAttachmentDescription LOAD_OP_CLEAR to auto-clear attachments
// - API for SubpassDependencies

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
    AttachmentManager& attachment_mgr,
    ClearBits clear_bits,
    ImageLayout initial_layout,
    ImageLayout final_layout,
    const std::vector<SubpassDescriptor>& subpass_descriptors)
    : RenderPass(device_ctx)
    , vk_render_pass_{VK_NULL_HANDLE}
    , final_layout_{final_layout}
    , num_subpasses_{0} {
  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(device_ctx);

  // attachment descs for renderpass createinfo
  std::vector<VkAttachmentDescription> vk_attachment_descs;
  // attachment refs for subpasses
  std::vector<VkAttachmentReference> vk_color_refs;
  VkAttachmentReference vk_depth_stencil_ref = {};
  bool have_depth_stencil = false;

  //
  // Create VkAttachmentDescriptors for each attachment
  // Create VkAttachmentReferences for all attachments to use with subpasses
  // Fill attachment index set to use for preserve attachment init
  //
  auto const& layout = attachment_mgr.getLayout();
  vk_attachment_descs.reserve(layout.attachments.size());
  std::set<uint32_t> attachment_id_set;

  // Select the loadOp to use if an attachment type is not marked for clearing
  // WARNING!
  // If initial layout is Undefined, and clearing is not set, the attachment
  // may contain garbage data, so this combination should only be used in
  // cases where the entire attachment will be overwritten (eg fullscreen passes)
  VkAttachmentLoadOp load_op = initial_layout == ImageLayout::kUndefined
                                   ? VK_ATTACHMENT_LOAD_OP_DONT_CARE
                                   : VK_ATTACHMENT_LOAD_OP_LOAD;

  std::vector<bool> all_color_attachments_blendable;
  for (auto const& item : layout.attachments) {
    auto attachment_index = layout.getIndex(item.bind_point);
    VkAttachmentDescription vk_desc = {};
    vk_desc.flags = 0;  // optional - alias bit
    vk_desc.format = vk_device.pixelFormatToVkFormat(item.format);
    vk_desc.samples = num_samples_to_vk_sample_flag_bits(item.num_samples);
    if (AttachmentManager::isColorAttachment(item.bind_point)) {
      vk_desc.initialLayout = image_layout_to_vk_image_layout(initial_layout, true);
      vk_desc.finalLayout = image_layout_to_vk_image_layout(final_layout, true);

      vk_desc.loadOp = any_bits_set(clear_bits & ClearBits::kColor)
                           ? VK_ATTACHMENT_LOAD_OP_CLEAR
                           : load_op;
      vk_desc.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

      VkAttachmentReference ref = {};
      ref.attachment = attachment_index;
      ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
      vk_color_refs.push_back(ref);
      all_color_attachments_blendable.push_back(is_blendable_pixel_format(item.format));
    } else {
      CHECK_EQ(have_depth_stencil, false)
          << "Only one depth / stencil attachment supported";
      vk_desc.loadOp = any_bits_set(clear_bits & ClearBits::kDepth)
                           ? VK_ATTACHMENT_LOAD_OP_CLEAR
                           : load_op;
      vk_desc.stencilLoadOp = any_bits_set(clear_bits & ClearBits::kStencil)
                                  ? VK_ATTACHMENT_LOAD_OP_CLEAR
                                  : load_op;

      // Set store ops. This determines if the values are retained after the
      // RenderPass completes
      // TODO: toss stencil? Make configurable?
      vk_desc.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
      vk_desc.stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE;

      // TODO: stencil vs depth+stencil
      vk_desc.initialLayout = image_layout_to_vk_image_layout(initial_layout, false);
      vk_desc.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

      vk_depth_stencil_ref.attachment = attachment_index;
      vk_depth_stencil_ref.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
      have_depth_stencil = true;
    }

    vk_attachment_descs.push_back(vk_desc);
    attachment_id_set.insert(attachment_index);
    vk_clear_values_.push_back(pixel_format_to_vk_clear_value(item.format));
  }

  //
  // Build SubpassDescriptions
  //
  uint32_t num_subpasses = subpass_descriptors.empty() ? 1 : subpass_descriptors.size();
  std::vector<VkSubpassDescription> vk_subpass_descs;
  vk_subpass_descs.reserve(num_subpasses);
  std::vector<SubpassData> subpass_data(num_subpasses);
  subpass_color_attachment_counts_.reserve(num_subpasses);
  subpass_color_attachments_blendable_.reserve(num_subpasses);

  if (subpass_descriptors.empty()) {
    // No subpass specified so use all attachments for required subpass 0
    VkSubpassDescription desc = {};
    desc.colorAttachmentCount = vk_color_refs.size();
    desc.pColorAttachments = vk_color_refs.data();
    subpass_color_attachment_counts_.push_back(desc.colorAttachmentCount);
    if (have_depth_stencil) {
      desc.pDepthStencilAttachment = &vk_depth_stencil_ref;
    }
    vk_subpass_descs.push_back(desc);
    subpass_color_attachments_blendable_.push_back(all_color_attachments_blendable);
  } else {
    // Iterate subpasses building SubpassData to hold temp vectors
    // and create VkSubpassDescriptions
    for (uint32_t i = 0; i < num_subpasses; ++i) {
      auto const& subpass = subpass_descriptors[i];
      auto& data = subpass_data[i];
      // Loop over subpass attachments building references and updating
      // unused attachments set needed to populate pPreserveAttachments
      auto unused_attachments = attachment_id_set;
      uint32_t color_attachment_count = 0;
      std::vector<bool> color_attachments_blendable;
      for (auto const& attachment : subpass.attachments) {
        auto attachment_index = layout.getIndex(attachment);
        if (AttachmentManager::isColorAttachment(attachment)) {
          VkAttachmentReference ref = {};
          ref.attachment = attachment_index;
          ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
          data.color_attachments.push_back(ref);
          color_attachment_count++;
          bool is_blendable = false;
          for (auto const& item : layout.attachments) {
            if (attachment_index == layout.getIndex(item.bind_point)) {
              is_blendable = is_blendable_pixel_format(item.format);
              break;
            }
          }
          color_attachments_blendable.resize(attachment_index + 1);
          color_attachments_blendable[attachment_index] = is_blendable;
        } else {
          data.depth_stencil_attachment = vk_depth_stencil_ref;
        }
        unused_attachments.erase(attachment_index);
      }
      subpass_color_attachment_counts_.push_back(color_attachment_count);
      subpass_color_attachments_blendable_.push_back(color_attachments_blendable);

      // Input attachments
      for (auto const& input_attachment : subpass_descriptors[i].input_attachments) {
        VkAttachmentReference input_ref = {};
        input_ref.attachment = layout.getIndex(input_attachment);
        input_ref.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        data.input_attachments.push_back(input_ref);
        unused_attachments.erase(input_ref.attachment);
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

  //
  // Subpass Dependencies
  //
  // Currently just handles dependencies for a single implicit subpass
  //
  std::array<VkSubpassDependency, 2> dependencies;
  VkAccessFlags access_flags =
      VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  VkPipelineStageFlags stage_flags = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  if (have_depth_stencil) {
    access_flags |= VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                    VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    stage_flags |= VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                   VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
  }
  // TODO: VK_ACCESS_INPUT_ATTACHMENT_READ_BIT
  dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
  dependencies[0].dstSubpass = 0;
  dependencies[0].srcStageMask = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
  dependencies[0].dstStageMask = stage_flags;
  dependencies[0].srcAccessMask = 0;
  dependencies[0].dstAccessMask = access_flags;
  dependencies[0].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;

  dependencies[1].srcSubpass = 0;
  dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
  dependencies[1].srcStageMask = stage_flags;
  dependencies[1].dstStageMask = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
  dependencies[1].srcAccessMask = access_flags;
  dependencies[1].dstAccessMask = 0;
  dependencies[1].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;

  // Create VkRenderPass
  VkRenderPassCreateInfo render_pass_ci = {};
  render_pass_ci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
  render_pass_ci.flags = 0;  // reserved
  render_pass_ci.attachmentCount = static_cast<uint32_t>(vk_attachment_descs.size());
  render_pass_ci.pAttachments = vk_attachment_descs.data();
  render_pass_ci.subpassCount = static_cast<uint32_t>(vk_subpass_descs.size());
  render_pass_ci.pSubpasses = vk_subpass_descs.data();
  render_pass_ci.dependencyCount = static_cast<uint32_t>(dependencies.size());
  render_pass_ci.pDependencies = dependencies.data();

  auto result = vkCreateRenderPass(
      vk_device.getHandle(), &render_pass_ci, nullptr, &vk_render_pass_);
  CHECK_VKRESULT(result, "Failed to create VkRenderPass");
}

VulkanRenderPass::~VulkanRenderPass() {
  cleanupResourceBase();
}

void VulkanRenderPass::updateImageLayouts(Framebuffer& framebuffer) const {
  auto& image_layout_mgr =
      static_cast<VulkanResourceManager*>(&getDeviceContext().getResourceManager())
          ->getImageLayoutManager();
  auto& attachment_mgr = framebuffer.getAttachmentManager();
  auto const& layout = attachment_mgr.getLayout();
  for (auto const& item : layout.attachments) {
    auto vk_image = static_cast<VulkanTexture2d*>(
                        attachment_mgr.getAttachmentTexture(item.bind_point))
                        ->getImage();
    if (AttachmentManager::isColorAttachment(item.bind_point)) {
      image_layout_mgr.addOrSetLayout(vk_image, final_layout_);
    } else {
      image_layout_mgr.addOrSetLayout(vk_image, ImageLayout::kAttachment);
    }
  }
}

uint32_t VulkanRenderPass::getSubpassColorAttachmentCount(uint32_t subpass_index) const {
  CHECK_LT(subpass_index, subpass_color_attachment_counts_.size());
  return subpass_color_attachment_counts_[subpass_index];
}

bool VulkanRenderPass::subpassColorAttachmentIsBlendable(
    uint32_t subpass_index,
    uint32_t color_attachment_index) const {
  CHECK_LT(subpass_index, subpass_color_attachments_blendable_.size());
  CHECK_LT(color_attachment_index,
           subpass_color_attachments_blendable_[subpass_index].size());
  return subpass_color_attachments_blendable_[subpass_index][color_attachment_index];
}

void VulkanRenderPass::cleanupResourceBase() {
  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());

  if (vk_render_pass_ != VK_NULL_HANDLE) {
    vkDestroyRenderPass(vk_device.getHandle(), vk_render_pass_, nullptr);
  }
  makeEmpty();
}

void VulkanRenderPass::clearAttachment(Framebuffer& framebuffer,
                                       Framebuffer::Attachment attachment,
                                       VulkanCommandBuffer& cmd_buffer,
                                       const VkRect2D& render_area,
                                       uint32_t subpass_index) {
  //
  // TODO: subpass support
  //
  auto& attachment_mgr = framebuffer.getAttachmentManager();
  auto* texture = attachment_mgr.getAttachmentTexture(attachment);
  CHECK(texture);

  constexpr VkClearColorValue black = {};
  constexpr VkClearDepthStencilValue zero = {};
  VkClearAttachment clear_attachment_info = {};
  clear_attachment_info.clearValue.color = black;
  clear_attachment_info.clearValue.depthStencil = zero;

  if (AttachmentManager::isColorAttachment(attachment)) {
    clear_attachment_info.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    clear_attachment_info.colorAttachment =
        attachment_mgr.getLayout().getIndex(attachment);
  } else {
    clear_attachment_info.aspectMask =
        VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
  }

  VkClearRect clear_rect = {};
  clear_rect.layerCount = 1;
  clear_rect.rect = render_area;
  vkCmdClearAttachments(
      cmd_buffer.getHandle(), 1, &clear_attachment_info, 1, &clear_rect);
}

void VulkanRenderPass::makeEmpty() {
  vk_render_pass_ = VK_NULL_HANDLE;
  num_subpasses_ = 0;
}

}  // namespace gfx
