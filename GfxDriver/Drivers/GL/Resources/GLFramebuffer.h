#pragma once

#include "GfxDriver/Drivers/GL/Resources/GLResource.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/Resources/AttachmentManager.h"
#include "GfxDriver/Resources/Framebuffer.h"
#include "GfxDriver/Types.h"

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
  explicit GLFramebuffer(const DeviceContext& device_ctx,
                         AttachmentManager& attachment_mgr);
  ~GLFramebuffer() override;
  GLFramebuffer() = delete;

  ResourceHandle getResourceHandle() const final { return fbo_; }

  uint32_t getWidth() const final;
  uint32_t getHeight() const final;
  uint32_t getNumSamples() const final;

  // removed from abstract API
  void readPixels(const Attachment attachment,
                  const uint32_t start_x,
                  const uint32_t start_y,
                  const uint32_t width,
                  const uint32_t height,
                  const PixelFormat pixel_format,
                  void* data);

  // removed from abstract API
  void blitToFramebuffer(Framebuffer& dst_fbo,
                         const Attachment src_attachment,
                         const uint32_t src_x,
                         const uint32_t src_y,
                         const uint32_t src_width,
                         const uint32_t src_height,
                         const Attachment dst_attachment,
                         const uint32_t dst_x,
                         const uint32_t dst_y,
                         const uint32_t dst_width,
                         const uint32_t dst_height,
                         const SamplerFilterMode filter);

  // removed from abstract API
  void copyPixelsToBoundPixelBuffer(const Attachment attachment,
                                    const uint32_t start_x,
                                    const uint32_t start_y,
                                    const uint32_t width,
                                    const uint32_t height,
                                    const uint64_t offset_bytes,
                                    const PixelFormat pixel_format);

  void resize(const uint32_t width, const uint32_t height) final;

  AttachmentManager& getAttachmentManager() const final;

  void activateEnabledAttachmentsForDrawing() final;

 private:
  // framebuffer object id
  gl::GLuint fbo_;

  // attachment manager
  AttachmentManager& attachment_mgr_;

  void initResource() final;
  void cleanupResourceBase() final;
  void makeEmpty() final;
};

}  // namespace GL
}  // namespace GfxDriver
