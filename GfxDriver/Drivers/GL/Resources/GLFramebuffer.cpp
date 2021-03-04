#include "GfxDriver/Drivers/GL/Resources/GLFramebuffer.h"

#include <glbinding/gl/bitfield.h>
#include <glbinding/gl/functions.h>

#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/Resources/GLPixelBuffer2d.h"
#include "GfxDriver/Drivers/GL/Resources/GLTexture2d.h"
#include "GfxDriver/Drivers/GL/Resources/Utils.h"
#include "GfxDriver/RenderError.h"
#include "GfxDriver/Resources/AttachmentManager.h"
#include "GfxDriver/Resources/Buffer.h"
#include "Shared/scope.h"

using namespace gl;

namespace gfx {
namespace GL {

static constexpr std::array<gl::GLenum,
                            static_cast<size_t>(Framebuffer::Attachment::kCOUNT)>
    glFramebufferAttachments{{gl::GL_DEPTH_ATTACHMENT,
                              gl::GL_STENCIL_ATTACHMENT,
                              gl::GL_DEPTH_STENCIL_ATTACHMENT,
                              gl::GL_COLOR_ATTACHMENT0,
                              gl::GL_COLOR_ATTACHMENT1,
                              gl::GL_COLOR_ATTACHMENT2,
                              gl::GL_COLOR_ATTACHMENT3}};

gl::GLenum framebufferAttachmentToGLEnum(const Framebuffer::Attachment value) {
  return glFramebufferAttachments[static_cast<int>(value)];
}

GLFramebuffer::GLFramebuffer(const DeviceContext& device_ctx,
                             const RenderPass& render_pass,
                             AttachmentManager& attachment_mgr,
                             uint32_t width,
                             uint32_t height,
                             uint32_t num_samples)
    : Framebuffer(device_ctx, render_pass, attachment_mgr, width, height, num_samples)
    , fbo_(0) {
  initResource();
}

GLFramebuffer::~GLFramebuffer() {
  cleanupResource();
}

void GLFramebuffer::initResource() {
  GLint curr_read_fbo = 0;
  GLint curr_draw_fbo = 0;
  CHECK_GL_ERROR(glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &curr_read_fbo));
  CHECK_GL_ERROR(glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &curr_draw_fbo));

  CHECK_GL_ERROR(glGenFramebuffers(1, &fbo_));
  CHECK_GL_ERROR(glBindFramebuffer(GL_FRAMEBUFFER, fbo_));

  if (attachment_mgr_.is_empty()) {
    setEmptyFramebufferDefaults();
  } else {
    auto const& all_attachments = attachment_mgr_.getAllAttachments();
    for (auto const& attachment : all_attachments) {
      auto* gl_texture = static_cast<const GLTexture2d*>(
          attachment_mgr_.getAttachmentTexture(attachment));
      CHECK_GL_ERROR(glFramebufferTexture2D(GL_FRAMEBUFFER,
                                            framebufferAttachmentToGLEnum(attachment),
                                            gl_texture->getTarget(),
                                            gl_texture->getResourceHandle(),
                                            0));
    }
  }

  activateEnabledAttachmentsForDrawing();

  GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);

  if (status != GL_FRAMEBUFFER_COMPLETE) {
    std::stringstream ss;
    ss << "Framebuffer error: 0x" << std::hex << static_cast<int>(status) << ".";

    switch (status) {
      case GL_FRAMEBUFFER_UNDEFINED:
        ss << " The default framebuffer does not exist.";
        break;
      case GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT:
        ss << " One or more of the framebuffer attachments are incomplete.";
        break;
      case GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT:
        ss << " The framebuffer does not have any images attached to it.";
        break;
      case GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER:
        ss << " The framebuffer has an undefined type for one or more of the color "
              "attachments for drawing.";
        break;
      case GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER:
        ss << " The framebuffer has an undefined type for one or more of the color "
              "attachments for reading.";
        break;
      case GL_FRAMEBUFFER_UNSUPPORTED:
        ss << " The combination of internal formats for the attachments is unsupported.";
        break;
      case GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE:
        ss << " The value of GL_TEXTURE_SAMPLES, "
              "GL_TEXTURE_FIXED_SAMPLE_LOCATIONS, and/or "
              "GL_TEXTURE_FIXED_SAMPLE_LOCATIONS is not the same for all attached "
              "textures.";
        break;
      case GL_FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS:
        ss << " A framebuffer attachment is layered, or all color attachments are not "
              "from textures of the same target";
        break;
      default:
        ss << " Encountered an undefined framebuffer error.";
        break;
    }

    THROW_RUNTIME_EX(ss.str());
  }

  CHECK_GL_ERROR(glBindFramebuffer(GL_READ_FRAMEBUFFER, curr_read_fbo));
  CHECK_GL_ERROR(glBindFramebuffer(GL_DRAW_FRAMEBUFFER, curr_draw_fbo));

  setUsable();
}

void GLFramebuffer::cleanupResourceBase() {
  if (fbo_) {
    CHECK_GL_ERROR(glDeleteFramebuffers(1, &fbo_));
  }
  makeEmpty();
}

void GLFramebuffer::makeEmpty() {
  fbo_ = 0;
}

void GLFramebuffer::readPixels(const Attachment attachment,
                               const uint32_t start_x,
                               const uint32_t start_y,
                               const uint32_t width,
                               const uint32_t height,
                               const PixelFormat pixel_format,
                               void* data) {
  RUNTIME_EX_ASSERT(attachment_mgr_.hasAttachment(attachment),
                    "Error trying to read pixels from fbo attachment " +
                        std::to_string(static_cast<int>(attachment)) +
                        ". Attachment doesn't exist.");

  validateUsability(__FILE__, __LINE__);

  GLint curr_read_buffer, curr_read_fbo;

  CHECK_GL_ERROR(glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &curr_read_fbo));

  bool bind = (curr_read_fbo != static_cast<GLint>(fbo_));
  if (bind) {
    CHECK_GL_ERROR(glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo_));
  }

  const auto isColor = AttachmentManager::isColorAttachment(attachment);
  if (isColor) {
    CHECK_GL_ERROR(glGetIntegerv(GL_READ_BUFFER, &curr_read_buffer));
    CHECK_GL_ERROR(glReadBuffer(framebufferAttachmentToGLEnum(attachment)));
  }
  const auto& gl_pixel_format = pixelFormatToGLEnum(pixel_format);
  CHECK_GL_ERROR(glReadPixels(start_x,
                              start_y,
                              width,
                              height,
                              gl_pixel_format.pixel_format,
                              gl_pixel_format.pixel_type,
                              data));

  if (isColor && curr_read_buffer != static_cast<GLint>(attachment)) {
    CHECK_GL_ERROR(glReadBuffer(static_cast<GLenum>(curr_read_buffer)));
  }

  if (bind) {
    CHECK_GL_ERROR(glBindFramebuffer(GL_READ_FRAMEBUFFER, curr_read_fbo));
  }
}

void GLFramebuffer::copyToFramebuffer(Framebuffer& dst_fbo,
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
                                      const SamplerFilterMode filter) {
  RUNTIME_EX_ASSERT(attachment_mgr_.hasAttachment(src_attachment),
                    "Error trying to blit fbo attachment " +
                        std::to_string(static_cast<int>(src_attachment)) +
                        ". Attachment doesn't exist in src fbo.");

  RUNTIME_EX_ASSERT(dst_fbo.getAttachmentManager().hasAttachment(dst_attachment),
                    "Error trying to blit fbo attachment " +
                        std::to_string(static_cast<int>(dst_attachment)) +
                        ". Attachment doesn't exist in dst fbo.");

  bool is_src_color = AttachmentManager::isColorAttachment(src_attachment);
  bool is_dst_color = AttachmentManager::isColorAttachment(dst_attachment);

  RUNTIME_EX_ASSERT(is_src_color == is_dst_color,
                    "Error trying to blit an fbo to another fbo. The attachments " +
                        std::to_string(static_cast<int>(src_attachment)) + " and " +
                        std::to_string(static_cast<int>(dst_attachment)) +
                        " are not compatible types.");

  if (!is_src_color) {
    RUNTIME_EX_ASSERT(src_attachment == dst_attachment,
                      "Error trying to blit an fbo to another fbo. The attachments " +
                          std::to_string(static_cast<int>(src_attachment)) + " and " +
                          std::to_string(static_cast<int>(dst_attachment)) +
                          " are not compatible types.");
  }

  RUNTIME_EX_ASSERT(
      src_width > 0 && src_height > 0 && dst_width > 0 && dst_height > 0,
      "Error trying to blit fbos: Invalid dimensions: " + std::to_string(src_width) +
          "x" + std::to_string(src_height) + " blit to " + std::to_string(dst_width) +
          "x" + std::to_string(dst_height));

  auto src_x0 = src_x + src_width;
  auto src_y0 = src_y + src_height;

  auto dst_x0 = dst_x + dst_width;
  auto dst_y0 = dst_y + dst_height;

  auto src_full_width = getWidth();
  auto src_full_height = getHeight();
  auto dst_full_width = dst_fbo.getWidth();
  auto dst_full_height = dst_fbo.getHeight();

  RUNTIME_EX_ASSERT(
      src_x <= src_full_width && src_x0 <= src_full_width && src_y <= src_full_height &&
          src_y0 <= src_full_height,
      "Error trying to blit fbos: src bounds extend beyond the bounds of the fbo - "
      "startPt: [" +
          std::to_string(src_x) + ", " + std::to_string(src_y) + "], endPt: [" +
          std::to_string(src_x0) + ", " + std::to_string(src_y0) + "], dims: " +
          std::to_string(src_full_width) + "x" + std::to_string(src_full_height));

  RUNTIME_EX_ASSERT(
      dst_x <= dst_full_width && dst_x0 <= dst_full_width && dst_y <= dst_full_height &&
          dst_y0 <= dst_full_height,
      "Error trying to blit fbos: dst bounds extend beyond the bounds of the fbo - "
      "startPt: [" +
          std::to_string(dst_x) + ", " + std::to_string(dst_y) + "], endPt: [" +
          std::to_string(dst_x0) + ", " + std::to_string(dst_y0) + "], dims: " +
          std::to_string(dst_full_width) + "x" + std::to_string(dst_full_height));

  ClearBufferMask mask;

  if (is_src_color) {
    mask = GL_COLOR_BUFFER_BIT;
  } else {
    switch (src_attachment) {
      case Attachment::kDepth:
        mask = GL_DEPTH_BUFFER_BIT;
        break;
      case Attachment::kStencil:
        mask = GL_STENCIL_BUFFER_BIT;
        break;
      case Attachment::kDepthStencil:
        mask = GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT;
        break;
      default:
        THROW_RUNTIME_EX("Error trying to blit fbos: unsupported attachment " +
                         std::to_string(static_cast<int>(src_attachment)));
    }
  }

  validateUsability(__FILE__, __LINE__);
  dst_fbo.validateUsability(__FILE__, __LINE__);

  GLint curr_read_buffer, curr_read_fbo;
  GLint curr_draw_buffer, curr_draw_fbo;
  GLint src_fbo_id = static_cast<GLint>(fbo_);
  GLint dst_fbo_id = static_cast<GLint>(dst_fbo.getResourceHandle());
  bool bind_src = false;
  bool bind_dst = false;

  // Get all state before changing
  CHECK_GL_ERROR(glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &curr_read_fbo));
  CHECK_GL_ERROR(glGetIntegerv(GL_READ_BUFFER, &curr_read_buffer));
  CHECK_GL_ERROR(glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &curr_draw_fbo));
  CHECK_GL_ERROR(glGetIntegerv(GL_DRAW_BUFFER, &curr_draw_buffer));

  ScopeGuard restore_bindings = [&]() {
    if (curr_read_buffer != static_cast<GLint>(src_attachment)) {
      CHECK_GL_ERROR(glReadBuffer(static_cast<GLenum>(curr_read_buffer)));
    }

    if (bind_src) {
      CHECK_GL_ERROR(glBindFramebuffer(GL_READ_FRAMEBUFFER, curr_read_fbo));
    }

    if (curr_draw_buffer != static_cast<GLint>(dst_attachment)) {
      CHECK_GL_ERROR(glDrawBuffer(static_cast<GLenum>(curr_draw_buffer)));
    }

    if (bind_dst) {
      CHECK_GL_ERROR(glBindFramebuffer(GL_DRAW_FRAMEBUFFER, curr_draw_fbo));
    }
  };

  // Bind framebuffers and drawbuffers
  bind_src = (curr_read_fbo != src_fbo_id);
  if (bind_src) {
    CHECK_GL_ERROR(glBindFramebuffer(GL_READ_FRAMEBUFFER, src_fbo_id));
  }
  bind_dst = (curr_draw_fbo != dst_fbo_id);
  if (bind_dst) {
    CHECK_GL_ERROR(glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dst_fbo_id));
  }

  CHECK_GL_ERROR(glReadBuffer(framebufferAttachmentToGLEnum(src_attachment)));
  CHECK_GL_ERROR(glDrawBuffer(framebufferAttachmentToGLEnum(dst_attachment)));

  CHECK_GL_ERROR(glBlitFramebuffer(src_x,
                                   src_y,
                                   src_x0,
                                   src_y0,
                                   dst_x,
                                   dst_y,
                                   dst_x0,
                                   dst_y0,
                                   mask,
                                   samplerFilterModeToGLEnum(filter)));
}

void GLFramebuffer::copyToFramebuffer(Framebuffer& dst_fbo,
                                      const std::vector<Attachment>& attachments,
                                      const uint32_t src_x,
                                      const uint32_t src_y,
                                      const uint32_t src_width,
                                      const uint32_t src_height,
                                      const uint32_t dst_x,
                                      const uint32_t dst_y,
                                      const uint32_t dst_width,
                                      const uint32_t dst_height) {
  RUNTIME_EX_ASSERT(
      src_width > 0 && src_height > 0 && dst_width > 0 && dst_height > 0,
      "Error trying to blit fbos: Invalid dimensions: " + std::to_string(src_width) +
          "x" + std::to_string(src_height) + " blit to " + std::to_string(dst_width) +
          "x" + std::to_string(dst_height));

  auto src_x0 = src_x + src_width;
  auto src_y0 = src_y + src_height;

  auto dst_x0 = dst_x + dst_width;
  auto dst_y0 = dst_y + dst_height;

  auto src_full_width = getWidth();
  auto src_full_height = getHeight();
  auto dst_full_width = dst_fbo.getWidth();
  auto dst_full_height = dst_fbo.getHeight();

  RUNTIME_EX_ASSERT(
      src_x <= src_full_width && src_x0 <= src_full_width && src_y <= src_full_height &&
          src_y0 <= src_full_height,
      "Error trying to blit fbos: src bounds extend beyond the bounds of the fbo - "
      "startPt: [" +
          std::to_string(src_x) + ", " + std::to_string(src_y) + "], endPt: [" +
          std::to_string(src_x0) + ", " + std::to_string(src_y0) + "], dims: " +
          std::to_string(src_full_width) + "x" + std::to_string(src_full_height));

  RUNTIME_EX_ASSERT(
      dst_x <= dst_full_width && dst_x0 <= dst_full_width && dst_y <= dst_full_height &&
          dst_y0 <= dst_full_height,
      "Error trying to blit fbos: dst bounds extend beyond the bounds of the fbo - "
      "startPt: [" +
          std::to_string(dst_x) + ", " + std::to_string(dst_y) + "], endPt: [" +
          std::to_string(dst_x0) + ", " + std::to_string(dst_y0) + "], dims: " +
          std::to_string(dst_full_width) + "x" + std::to_string(dst_full_height));

  ClearBufferMask mask;

  validateUsability(__FILE__, __LINE__);
  dst_fbo.validateUsability(__FILE__, __LINE__);

  GLint curr_read_buffer, curr_read_fbo;
  GLint curr_draw_buffer, curr_draw_fbo;
  GLint src_fbo_id = static_cast<GLint>(fbo_);
  GLint dst_fbo_id = static_cast<GLint>(dst_fbo.getResourceHandle());
  bool bind_src = false;
  bool bind_dst = false;

  // Get all state before changing
  CHECK_GL_ERROR(glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &curr_read_fbo));
  CHECK_GL_ERROR(glGetIntegerv(GL_READ_BUFFER, &curr_read_buffer));
  CHECK_GL_ERROR(glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &curr_draw_fbo));
  CHECK_GL_ERROR(glGetIntegerv(GL_DRAW_BUFFER, &curr_draw_buffer));

  ScopeGuard restore_bindings = [&]() {
    if (curr_read_buffer != static_cast<GLint>(attachments.back())) {
      CHECK_GL_ERROR(glReadBuffer(static_cast<GLenum>(curr_read_buffer)));
    }

    if (bind_src) {
      CHECK_GL_ERROR(glBindFramebuffer(GL_READ_FRAMEBUFFER, curr_read_fbo));
    }

    if (curr_draw_buffer != static_cast<GLint>(attachments.back())) {
      CHECK_GL_ERROR(glDrawBuffer(static_cast<GLenum>(curr_draw_buffer)));
    }

    if (bind_dst) {
      CHECK_GL_ERROR(glBindFramebuffer(GL_DRAW_FRAMEBUFFER, curr_draw_fbo));
    }
  };

  // Bind read and draw framebuffer
  bind_src = (curr_read_fbo != src_fbo_id);
  if (bind_src) {
    CHECK_GL_ERROR(glBindFramebuffer(GL_READ_FRAMEBUFFER, src_fbo_id));
  }
  bind_dst = (curr_draw_fbo != dst_fbo_id);
  if (bind_dst) {
    CHECK_GL_ERROR(glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dst_fbo_id));
  }

  for (auto const& attachment : attachments) {
    RUNTIME_EX_ASSERT(attachment_mgr_.hasAttachment(attachment),
                      "Error trying to blit fbo attachment " +
                          std::to_string(static_cast<int>(attachment)) +
                          ". Attachment doesn't exist in src fbo.");

    RUNTIME_EX_ASSERT(dst_fbo.getAttachmentManager().hasAttachment(attachment),
                      "Error trying to blit fbo attachment " +
                          std::to_string(static_cast<int>(attachment)) +
                          ". Attachment doesn't exist in dst fbo.");

    if (AttachmentManager::isColorAttachment(attachment)) {
      mask = GL_COLOR_BUFFER_BIT;
    } else {
      switch (attachment) {
        case Attachment::kDepth:
          mask = GL_DEPTH_BUFFER_BIT;
          break;
        case Attachment::kStencil:
          mask = GL_STENCIL_BUFFER_BIT;
          break;
        case Attachment::kDepthStencil:
          mask = GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT;
          break;
        default:
          THROW_RUNTIME_EX("Error trying to blit fbos: unsupported attachment " +
                           std::to_string(static_cast<int>(attachment)));
      }
    }

    CHECK_GL_ERROR(glReadBuffer(framebufferAttachmentToGLEnum(attachment)));
    CHECK_GL_ERROR(glDrawBuffer(framebufferAttachmentToGLEnum(attachment)));

    CHECK_GL_ERROR(
        glBlitFramebuffer(src_x,
                          src_y,
                          src_x0,
                          src_y0,
                          dst_x,
                          dst_y,
                          dst_x0,
                          dst_y0,
                          mask,
                          samplerFilterModeToGLEnum(SamplerFilterMode::kNearest)));
  }
}

void GLFramebuffer::copyToPixelBuffer(PixelBuffer2d& dst_pbo,
                                      const Attachment attachment,
                                      const uint32_t start_x,
                                      const uint32_t start_y,
                                      const uint32_t width,
                                      const uint32_t height,
                                      const uint64_t offset_bytes,
                                      const PixelFormat pixel_format) {
  auto& gl_context = getOpenGLContextNonConst(this);

  RUNTIME_EX_ASSERT(attachment_mgr_.hasAttachment(attachment),
                    "Error trying to read pixels from fbo attachment " +
                        std::to_string(static_cast<int>(attachment)) +
                        ". Attachment doesn't exist.");

  validateUsability(__FILE__, __LINE__);

  bool fbo_bind{false};
  GLint curr_read_buffer{0}, curr_read_fbo{0};

  ScopeGuard const unbind = [&] {
    gl_context.bindWritePixelBuffer(nullptr);
    if (curr_read_buffer != static_cast<GLint>(attachment)) {
      CHECK_GL_ERROR(glReadBuffer(static_cast<GLenum>(curr_read_buffer)));
    }
    if (fbo_bind) {
      CHECK_GL_ERROR(glBindFramebuffer(GL_READ_FRAMEBUFFER, curr_read_fbo));
    }
  };

  CHECK_GL_ERROR(glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &curr_read_fbo));
  fbo_bind = (curr_read_fbo != static_cast<GLint>(fbo_));
  if (fbo_bind) {
    CHECK_GL_ERROR(glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo_));
  }

  CHECK_GL_ERROR(glGetIntegerv(GL_READ_BUFFER, &curr_read_buffer));
  CHECK_GL_ERROR(glReadBuffer(framebufferAttachmentToGLEnum(attachment)));

  auto& gl_pbo = static_cast<GL::GLPixelBuffer2d&>(dst_pbo);
  gl_context.bindWritePixelBuffer(&gl_pbo);

  const auto& gl_pixel_format = pixelFormatToGLEnum(pixel_format);
  CHECK_GL_ERROR(glReadPixels(start_x,
                              start_y,
                              width,
                              height,
                              gl_pixel_format.pixel_format,
                              gl_pixel_format.pixel_type,
                              BUFFER_OFFSET(offset_bytes)));
}

void GLFramebuffer::resize(uint32_t width, uint32_t height) {
  width_ = width;
  height_ = height;
  DeviceContext::ContextGuard ctx_guard(&getDeviceContext(), true);
  if (attachment_mgr_.is_empty()) {
    setEmptyFramebufferDefaults();
  } else {
    auto const& all_attachments = attachment_mgr_.getAllAttachments();
    for (auto const& attachment : all_attachments) {
      attachment_mgr_.getAttachmentTexture(attachment)->resize(width, height);
    }
  }
}

void GLFramebuffer::activateEnabledAttachmentsForDrawing() {
  std::vector<gl::GLenum> active_color_attachments;

  auto enabled_color_attachments = attachment_mgr_.getEnabledColorAttachments();
  for (auto const& enabled_color_attachment : enabled_color_attachments) {
    active_color_attachments.push_back(
        framebufferAttachmentToGLEnum(enabled_color_attachment));
  }

  if (!active_color_attachments.size()) {
    active_color_attachments.push_back(GL_NONE);
  }

  CHECK_GL_ERROR(glNamedFramebufferDrawBuffers(
      fbo_, active_color_attachments.size(), &active_color_attachments[0]));
}

void GLFramebuffer::setEmptyFramebufferDefaults() {
  // The Framebuffer is empty (likely for use with load/store passes). We need to set
  // the default width, height, and num samples which will be used to control the
  // rasterizer and allow the completeness checks to pass
  // https://www.khronos.org/registry/OpenGL/extensions/ARB/ARB_framebuffer_no_attachments.txt
  CHECK_GL_ERROR(
      glNamedFramebufferParameteriEXT(fbo_, GL_FRAMEBUFFER_DEFAULT_WIDTH, width_));
  CHECK_GL_ERROR(
      glNamedFramebufferParameteriEXT(fbo_, GL_FRAMEBUFFER_DEFAULT_HEIGHT, height_));
  CHECK_GL_ERROR(glNamedFramebufferParameteriEXT(fbo_, GL_FRAMEBUFFER_DEFAULT_LAYERS, 1));
  CHECK_GL_ERROR(glNamedFramebufferParameteriEXT(
      fbo_, GL_FRAMEBUFFER_DEFAULT_SAMPLES, num_samples_));
}

}  // namespace GL
}  // namespace gfx
