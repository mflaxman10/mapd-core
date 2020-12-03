#include "GfxDriver/Drivers/GL/Resources/GLRenderPass.h"

namespace gfx {
namespace GL {

GLRenderPass::GLRenderPass(const DeviceContext& device_ctx,
                           AttachmentManager& attachment_mgr,
                           bool do_clear_attachments,
                           const std::vector<SubpassDescriptor>& subpass_descriptors)
    : RenderPass{device_ctx}, do_clear_attachments_{do_clear_attachments} {
  if (subpass_descriptors.empty()) {
    subpass_attachments_.emplace_back(attachment_mgr.getAllAttachments());
  } else {
    subpass_attachments_.reserve(subpass_descriptors.size());
    for (auto const& subpass : subpass_descriptors) {
      subpass_attachments_.emplace_back(subpass.attachments);
    }
  }
}

const Framebuffer::AttachmentVector& GLRenderPass::getSubpassAttachments(
    uint32_t subpass_index) const {
  CHECK_LT(subpass_index, subpass_attachments_.size());
  return subpass_attachments_[subpass_index];
}

void GLRenderPass::cleanupResourceBase() {}

void GLRenderPass::makeEmpty() {
  subpass_attachments_.clear();
}

}  // namespace GL
}  // namespace gfx
