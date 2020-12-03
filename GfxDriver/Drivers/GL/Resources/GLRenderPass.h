#pragma once

#include "GfxDriver/Resources/RenderPass.h"

namespace gfx {
namespace GL {

class GLRenderPass : public RenderPass {
 public:
  explicit GLRenderPass(const DeviceContext& device_ctx,
                        AttachmentManager& attachment_mgr,
                        bool do_clear_attachments,
                        const std::vector<SubpassDescriptor>& subpass_descriptors);
  ~GLRenderPass() override = default;

  // RenderPass
  uint32_t getNumSubpasses() const override { return subpass_attachments_.size(); }

  ResourceHandle getResourceHandle() const override { return 0u; }

  // GLRenderPass
  bool doClearAttachments() const { return do_clear_attachments_; }
  const Framebuffer::AttachmentVector& getSubpassAttachments(
      uint32_t subpass_index) const;

 private:
  std::vector<Framebuffer::AttachmentVector> subpass_attachments_;
  bool do_clear_attachments_;

  void cleanupResourceBase() override;
  void makeEmpty() override;
};

}  // namespace GL
}  // namespace gfx
