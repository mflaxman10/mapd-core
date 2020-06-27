#include "GfxDriver/Resources/Framebuffer.h"

#include "GfxDriver/RenderError.h"
#include "GfxDriver/Resources/AttachmentManager.h"

namespace gfx {

Framebuffer::Framebuffer(const DeviceContext& device_context,
                         const RenderPass& render_pass,
                         AttachmentManager& attachment_mgr,
                         uint32_t width,
                         uint32_t height,
                         uint32_t num_samples)
    : Resource(device_context, ResourceType::kFramebuffer)
    , attachment_mgr_{attachment_mgr}
    , width_{width}
    , height_{height}
    , num_samples_{num_samples} {
  attachment_mgr_.validateAttachments(width_, height_, num_samples_);
}

Framebuffer::~Framebuffer() {}

std::string to_string(const Framebuffer::Attachment value) {
  switch (value) {
    case Framebuffer::Attachment::kDepth:
      return "Depth";
    case Framebuffer::Attachment::kStencil:
      return "Stencil";
    case Framebuffer::Attachment::kDepthStencil:
      return "Depth/Stencil";
    case Framebuffer::Attachment::kColor0:
      return "Color[0]";
    case Framebuffer::Attachment::kColor1:
      return "Color[1]";
    case Framebuffer::Attachment::kColor2:
      return "Color[2]";
    case Framebuffer::Attachment::kColor3:
      return "Color[3]";
    case Framebuffer::Attachment::kCOUNT:
      CHECK(false);
    default:
      CHECK(false);
  }
  return "";
}

}  // namespace gfx

std::ostream& operator<<(std::ostream& os, const gfx::Framebuffer::Attachment value) {
  os << gfx::to_string(value);
  return os;
}
