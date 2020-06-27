#pragma once

#include "GfxDriver/Resources/RenderPass.h"

namespace gfx {
namespace GL {

class GLRenderPass : public RenderPass {
 public:
  explicit GLRenderPass(const DeviceContext& device_ctx,
                        const AttachmentManager& attachment_mgr,
                        const std::vector<SubpassDescriptor>& subpass_descriptors);
  ~GLRenderPass() override = default;

  // RenderPass
  uint32_t getNumSubpasses() const override { return subpass_attachments_.size(); }

  ResourceHandle getResourceHandle() const override { return 0u; }

  // GLRenderPass
  virtual const Framebuffer::AttachmentVector& getSubpassAttachments(
      uint32_t subpass_index) const;

 private:
  std::vector<Framebuffer::AttachmentVector> subpass_attachments_;

  void cleanupResourceBase() override;
  void makeEmpty() override;
};

}  // namespace GL
}  // namespace gfx
