#include "GfxDriver/Drivers/GL/Resources/GLRenderPass.h"

namespace gfx {
namespace GL {

GLRenderPass::GLRenderPass(const DeviceContext& device_ctx,
                           std::string_view resource_tracking_string,
                           const Framebuffer::Layout& layout,
                           ClearBits clear_bits,
                           const std::vector<SubpassDescriptor>& subpass_descriptors)
    : RenderPass(device_ctx, resource_tracking_string), clear_bits_{clear_bits} {
  Framebuffer::AttachmentSet used_attachment_set;
  if (subpass_descriptors.empty()) {
    // An empty descriptor vector uses all attachments in the single implicit subpass
    subpass_attachments_.emplace_back(layout.getAttachmentBindingVector());
    used_attachment_set = layout.getAttachmentBindingSet();
  } else {
    // copy the set into an AttachmentVector which we need to enable/disable them
    auto num_subpasses = subpass_descriptors.size();
    subpass_attachments_.reserve(num_subpasses);
    subpass_dependency_bits_.reserve(num_subpasses);
    for (auto const& subpass : subpass_descriptors) {
      subpass_attachments_.emplace_back(subpass.attachments.begin(),
                                        subpass.attachments.end());
      used_attachment_set.insert(subpass.attachments.begin(), subpass.attachments.end());
      subpass_dependency_bits_.push_back(subpass.dependencies);
    }
  }
  // Build vector of attachments to clear on beginRenderPass. To match Vulkan
  // behavior, the attachment must be used by a subpass, and the clear bit for
  // the type of attachment (color, depth, depth-stencil) must be set. In the
  // case of an empty subpass vector, assume all attachments are used
  for (auto const& attachment : used_attachment_set) {
    if (AttachmentManager::isColorAttachment(attachment) &&
        any_bits_set(clear_bits & ClearBits::kColor)) {
      attachments_to_clear_.push_back(attachment);
    } else if (any_bits_set(clear_bits & ClearBits::kDepthStencil)) {
      // Treat depth and stencil together relying on glClear bits to clear just
      // depth or stencil
      attachments_to_clear_.push_back(attachment);
    }
  }
}

const Framebuffer::AttachmentVector& GLRenderPass::getAttachmentsToClear() const {
  return attachments_to_clear_;
}

const Framebuffer::AttachmentVector& GLRenderPass::getSubpassAttachments(
    uint32_t subpass_index) const {
  CHECK_LT(subpass_index, subpass_attachments_.size());
  return subpass_attachments_[subpass_index];
}

const SubpassDependencyBits GLRenderPass::getSubpassDependencyBits(
    uint32_t subpass_index) const {
  CHECK_LT(subpass_index, subpass_dependency_bits_.size());
  return subpass_dependency_bits_[subpass_index];
}

void GLRenderPass::cleanupResourceBase() {}

void GLRenderPass::makeEmpty() {
  subpass_attachments_.clear();
}

}  // namespace GL
}  // namespace gfx
