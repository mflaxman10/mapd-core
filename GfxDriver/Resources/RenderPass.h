#pragma once

#include "GfxDriver/Resources/Resource.h"

#include <vector>

#include "GfxDriver/Resources/AttachmentManager.h"
#include "GfxDriver/Resources/Framebuffer.h"
#include "GfxDriver/Types.h"

namespace gfx {

struct SubpassDescriptor {
  Framebuffer::AttachmentVector attachments;
  Framebuffer::AttachmentVector input_attachments;
};

class RenderPass : public Resource {
 public:
  explicit RenderPass(const DeviceContext& device_ctx);
  virtual ~RenderPass() = default;

  virtual uint32_t getNumSubpasses() const = 0;

  virtual void updateImageLayouts(Framebuffer& framebuffer) const {}
};

}  // namespace gfx
