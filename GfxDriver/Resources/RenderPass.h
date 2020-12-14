#pragma once

#include "GfxDriver/Resources/Resource.h"

#include <vector>

#include "GfxDriver/Resources/AttachmentManager.h"
#include "GfxDriver/Resources/Framebuffer.h"
#include "GfxDriver/Types.h"
#include "Shared/EnumBitmaskOps.h"

namespace gfx {

struct SubpassDescriptor {
  Framebuffer::AttachmentVector attachments;
  Framebuffer::AttachmentVector input_attachments;
};

class RenderPass : public Resource {
 public:
  enum class ClearBits {
    kNone = 0x0000,
    kColor = 0x0001,
    kDepth = 0x0002,
    kStencil = 0x0004,
    kDepthStencil = kDepth | kStencil,
    kAll = 0xffff
  };

  explicit RenderPass(const DeviceContext& device_ctx);
  virtual ~RenderPass() = default;

  virtual uint32_t getNumSubpasses() const = 0;

  virtual void updateImageLayouts(Framebuffer& framebuffer) const {}
};

}  // namespace gfx

ENABLE_BITMASK_OPS(::gfx::RenderPass::ClearBits);
