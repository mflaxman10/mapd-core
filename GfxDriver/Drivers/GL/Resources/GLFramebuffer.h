#ifndef GFXDRIVER_GL_RESOURCES_GLFRAMEBUFFER_H_
#define GFXDRIVER_GL_RESOURCES_GLFRAMEBUFFER_H_

#include "../Types.h"
#include "GLResource.h"
#include "Types.h"

#include <GfxDriver/Resources/AttachmentManager.h>
#include <GfxDriver/Resources/Framebuffer.h>
#include <GfxDriver/Types.h>

namespace GfxDriver {
namespace GL {

///////////////////////////////////////////////////////////////////////
/**
 * GLFramebuffer
 *  Class used for managing framebuffers for backend rendering of
 *  database queries.
 */
class GLFramebuffer : public Framebuffer {
 public:
  explicit GLFramebuffer(const DeviceContext& deviceCtx,
                         AttachmentManager& attachmentMgr);
  ~GLFramebuffer() override;
  GLFramebuffer() = delete;

  ResourceHandle getResourceHandle() const final { return _fbo; }

  uint32_t getWidth() const final;
  uint32_t getHeight() const final;
  uint32_t getNumSamples() const final;

  // removed from abstract API
  void readPixels(const Attachment attachment,
                  const uint32_t startx,
                  const uint32_t starty,
                  const uint32_t width,
                  const uint32_t height,
                  const PixelFormat pixelFormat,
                  void* data);

  // removed from abstract API
  void blitToFramebuffer(Framebuffer& dstFbo,
                         const Attachment srcAttachment,
                         const uint32_t srcX,
                         const uint32_t srcY,
                         const uint32_t srcWidth,
                         const uint32_t srcHeight,
                         const Attachment dstAttachment,
                         const uint32_t dstX,
                         const uint32_t dstY,
                         const uint32_t dstWidth,
                         const uint32_t dstHeight,
                         const SamplerFilterMode filter);

  // removed from abstract API
  void copyPixelsToBoundPixelBuffer(const Attachment attachment,
                                    const uint32_t startx,
                                    const uint32_t starty,
                                    const uint32_t width,
                                    const uint32_t height,
                                    const uint64_t offsetBytes,
                                    const PixelFormat pixelFormat);

  void resize(const uint32_t width, const uint32_t height) final;

  AttachmentManager& getAttachmentManager() const final;

  void activateEnabledAttachmentsForDrawing() final;

 private:
  // framebuffer object id
  gl::GLuint _fbo;

  // attachment manager
  AttachmentManager& _attachmentMgr;

  void _initResource() final;
  void _cleanupResource() final;
  void _makeEmpty() final;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLFRAMEBUFFER_H_
