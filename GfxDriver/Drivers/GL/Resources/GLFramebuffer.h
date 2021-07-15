#pragma once

#include "GfxDriver/Drivers/GL/Resources/GLResource.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/Resources/Framebuffer.h"
#include "GfxDriver/Resources/PixelBuffer2d.h"
#include "GfxDriver/Types.h"

namespace gfx {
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
                         std::string_view resource_tracking_string,
                         const RenderPass& render_pass,
                         AttachmentManager& attachment_mgr,
                         uint32_t width,
                         uint32_t height,
                         uint32_t num_samples);
  ~GLFramebuffer() override;
  GLFramebuffer() = delete;

  ResourceHandle getResourceHandle() const final { return fbo_; }

  void readPixels(const Attachment attachment,
                  const uint32_t start_x,
                  const uint32_t start_y,
                  const uint32_t width,
                  const uint32_t height,
                  const PixelFormat pixel_format,
                  void* data) final;

  void copyToFramebuffer(Framebuffer& dst_fbo,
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
                         const SamplerFilterMode filter) final;

  void copyToFramebuffer(Framebuffer& dst_fbo,
                         const std::vector<Attachment>& attachments,
                         const uint32_t src_x,
                         const uint32_t src_y,
                         const uint32_t src_width,
                         const uint32_t src_height,
                         const uint32_t dst_x,
                         const uint32_t dst_y,
                         const uint32_t dst_width,
                         const uint32_t dst_height,
                         const bool do_async_copy) final;

  void copyToPixelBuffer(PixelBuffer2d& dst_pbo,
                         const Attachment attachment,
                         const uint32_t start_x,
                         const uint32_t start_y,
                         const uint32_t width,
                         const uint32_t height,
                         const uint64_t offset_bytes,
                         const PixelFormat pixel_format) final;

  void resize(const uint32_t width, const uint32_t height) final;

  void activateEnabledAttachmentsForDrawing() final;

 private:
  // framebuffer object id
  gl::GLuint fbo_;

  void initResource() final;
  void cleanupResourceBase() final;
  void makeEmpty() final;

  void setEmptyFramebufferDefaults();
};

}  // namespace GL
}  // namespace gfx
