#include <GfxDriver/RenderError.h>

#include "Framebuffer.h"

namespace GfxDriver {

Framebuffer::Framebuffer(const DeviceContext& deviceCtx)
    : Resource(deviceCtx, ResourceType::kFramebuffer) {}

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

}  // namespace GfxDriver

std::ostream& operator<<(std::ostream& os,
                         const GfxDriver::Framebuffer::Attachment value) {
  os << GfxDriver::to_string(value);
  return os;
}
