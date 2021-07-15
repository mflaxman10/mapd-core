#pragma once

#include "GfxDriver/Resources/RenderPass.h"

namespace gfx {
namespace GL {

class GLRenderPass : public RenderPass {
 public:
  explicit GLRenderPass(const DeviceContext& device_ctx,
                        std::string_view resource_tracking_string,
                        const Framebuffer::Layout& layout,
                        ClearBits clear_bits,
                        const std::vector<SubpassDescriptor>& subpass_descriptors);
  ~GLRenderPass() override = default;

  // RenderPass
  uint32_t getNumSubpasses() const override { return subpass_attachments_.size(); }

  ResourceHandle getResourceHandle() const override { return 0u; }

  // GLRenderPass
  ClearBits getClearBits() const { return clear_bits_; }

  // Get attachments used (not passthrough) by any subpass. Used for clearing
  const Framebuffer::AttachmentVector& getAttachmentsToClear() const;

  // Get attachments used by a specific subpass
  const Framebuffer::AttachmentVector& getSubpassAttachments(
      uint32_t subpass_index) const;

  // Get explicit subpass dependencies for a subpass
  const SubpassDependencyBits getSubpassDependencyBits(uint32_t subpass_index) const;

 private:
  std::vector<Framebuffer::AttachmentVector> subpass_attachments_;
  Framebuffer::AttachmentVector attachments_to_clear_;
  std::vector<SubpassDependencyBits> subpass_dependency_bits_;
  ClearBits clear_bits_;

  void cleanupResourceBase() override;
  void makeEmpty() override;
};

}  // namespace GL
}  // namespace gfx
