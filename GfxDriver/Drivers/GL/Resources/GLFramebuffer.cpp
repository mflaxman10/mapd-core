#include "GLFramebuffer.h"
#include "../../../RenderError.h"
#include "../MapDGL.h"
#include "../OpenGLContext.h"
#include "GLPixelBuffer2d.h"
#include "GLTexture2d.h"

#include "Utils.h"

#include <glbinding/gl/bitfield.h>
#include <glbinding/gl/functions.h>

using namespace gl;

namespace GfxDriver {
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

GLFramebuffer::GLFramebuffer(const DeviceContext& deviceCtx,
                             AttachmentManager& attachmentMgr)
    : Framebuffer(deviceCtx), _fbo(0), _attachmentMgr(attachmentMgr) {
  _initResource();
}

GLFramebuffer::~GLFramebuffer() {
  cleanupResource();
}

void GLFramebuffer::_initResource() {
  GLint currReadFbo;
  GLint currDrawFbo;

  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &currReadFbo));
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &currDrawFbo));

  MAPD_CHECK_GL_ERROR(glGenFramebuffers(1, &_fbo));
  MAPD_CHECK_GL_ERROR(glBindFramebuffer(GL_FRAMEBUFFER, _fbo));

  auto const& allAttachments = _attachmentMgr.getAllAttachments();
  for (auto const& attachment : allAttachments) {
    auto glTexturePtr =
        static_cast<const GLTexture2d*>(_attachmentMgr.getAttachmentTexture(attachment));
    MAPD_CHECK_GL_ERROR(glFramebufferTexture2D(GL_FRAMEBUFFER,
                                               framebufferAttachmentToGLEnum(attachment),
                                               glTexturePtr->getTarget(),
                                               glTexturePtr->getResourceHandle(),
                                               0));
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

  MAPD_CHECK_GL_ERROR(glBindFramebuffer(GL_READ_FRAMEBUFFER, currReadFbo));
  MAPD_CHECK_GL_ERROR(glBindFramebuffer(GL_DRAW_FRAMEBUFFER, currDrawFbo));

  _setUsable();
}  // namespace Resources

void GLFramebuffer::_cleanupResource() {
  if (_fbo) {
    MAPD_CHECK_GL_ERROR(glDeleteFramebuffers(1, &_fbo));
  }
  _makeEmpty();
}

void GLFramebuffer::_makeEmpty() {
  _fbo = 0;
  _attachmentMgr.clear();
}

uint32_t GLFramebuffer::getWidth() const {
  // @TODO(se) this could be more elegant
  auto const& allAttachments = _attachmentMgr.getAllAttachments();
  if (allAttachments.size()) {
    return _attachmentMgr.getAttachmentTexture(allAttachments[0])->getWidth();
  }
  return 0;
}

uint32_t GLFramebuffer::getHeight() const {
  auto const& allAttachments = _attachmentMgr.getAllAttachments();
  if (allAttachments.size()) {
    return _attachmentMgr.getAttachmentTexture(allAttachments[0])->getHeight();
  }
  return 0;
}

uint32_t GLFramebuffer::getNumSamples() const {
  auto const& allAttachments = _attachmentMgr.getAllAttachments();
  if (allAttachments.size()) {
    return _attachmentMgr.getAttachmentTexture(allAttachments[0])->getNumSamples();
  }
  return 0;
}

void GLFramebuffer::readPixels(const Attachment attachment,
                               const uint32_t startx,
                               const uint32_t starty,
                               const uint32_t width,
                               const uint32_t height,
                               const PixelFormat pixelFormat,
                               void* data) {
  RUNTIME_EX_ASSERT(_attachmentMgr.hasAttachment(attachment),
                    "Error trying to read pixels from fbo attachment " +
                        std::to_string(static_cast<int>(attachment)) +
                        ". Attachment doesn't exist.");

  validateUsability(__FILE__, __LINE__);

  GLint currReadBuffer, currReadFbo;

  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &currReadFbo));

  bool bind = (currReadFbo != static_cast<GLint>(_fbo));
  if (bind) {
    MAPD_CHECK_GL_ERROR(glBindFramebuffer(GL_READ_FRAMEBUFFER, _fbo));
  }

  const auto isColor = AttachmentManager::isColorAttachment(attachment);
  if (isColor) {
    MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_READ_BUFFER, &currReadBuffer));
    MAPD_CHECK_GL_ERROR(glReadBuffer(framebufferAttachmentToGLEnum(attachment)));
  }
  const auto& glPixelFormat = pixelFormatToGLEnum(pixelFormat);
  MAPD_CHECK_GL_ERROR(glReadPixels(startx,
                                   starty,
                                   width,
                                   height,
                                   glPixelFormat.pixelFormat,
                                   glPixelFormat.pixelType,
                                   data));

  if (isColor && currReadBuffer != static_cast<GLint>(attachment)) {
    MAPD_CHECK_GL_ERROR(glReadBuffer(static_cast<GLenum>(currReadBuffer)));
  }

  if (bind) {
    MAPD_CHECK_GL_ERROR(glBindFramebuffer(GL_READ_FRAMEBUFFER, currReadFbo));
  }
}

void GLFramebuffer::blitToFramebuffer(Framebuffer& dstFbo,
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
                                      const SamplerFilterMode filter) {
  RUNTIME_EX_ASSERT(_attachmentMgr.hasAttachment(srcAttachment),
                    "Error trying to blit fbo attachment " +
                        std::to_string(static_cast<int>(srcAttachment)) +
                        ". Attachment doesn't exist in src fbo.");

  RUNTIME_EX_ASSERT(dstFbo.getAttachmentManager().hasAttachment(dstAttachment),
                    "Error trying to blit fbo attachment " +
                        std::to_string(static_cast<int>(dstAttachment)) +
                        ". Attachment doesn't exist in dst fbo.");

  bool isSrcColor = AttachmentManager::isColorAttachment(srcAttachment);
  bool isDstColor = AttachmentManager::isColorAttachment(dstAttachment);

  RUNTIME_EX_ASSERT(isSrcColor == isDstColor,
                    "Error trying to blit an fbo to another fbo. The attachments " +
                        std::to_string(static_cast<int>(srcAttachment)) + " and " +
                        std::to_string(static_cast<int>(dstAttachment)) +
                        " are not compatible types.");

  if (!isSrcColor) {
    RUNTIME_EX_ASSERT(srcAttachment == dstAttachment,
                      "Error trying to blit an fbo to another fbo. The attachments " +
                          std::to_string(static_cast<int>(srcAttachment)) + " and " +
                          std::to_string(static_cast<int>(dstAttachment)) +
                          " are not compatible types.");
  }

  RUNTIME_EX_ASSERT(
      srcWidth > 0 && srcHeight > 0 && dstWidth > 0 && dstHeight > 0,
      "Error trying to blit fbos: Invalid dimensions: " + std::to_string(srcWidth) + "x" +
          std::to_string(srcHeight) + " blit to " + std::to_string(dstWidth) + "x" +
          std::to_string(dstHeight));

  auto srcX0 = srcX + srcWidth;
  auto srcY0 = srcY + srcHeight;

  auto dstX0 = dstX + dstWidth;
  auto dstY0 = dstY + dstHeight;

  auto srcFullWidth = getWidth();
  auto srcFullHeight = getHeight();
  auto dstFullWidth = dstFbo.getWidth();
  auto dstFullHeight = dstFbo.getHeight();

  RUNTIME_EX_ASSERT(
      srcX <= srcFullWidth && srcX0 <= srcFullWidth && srcY <= srcFullHeight &&
          srcY0 <= srcFullHeight,
      "Error trying to blit fbos: src bounds extend beyond the bounds of the fbo - "
      "startPt: [" +
          std::to_string(srcX) + ", " + std::to_string(srcY) + "], endPt: [" +
          std::to_string(srcX0) + ", " + std::to_string(srcY0) + "], dims: " +
          std::to_string(srcFullWidth) + "x" + std::to_string(srcFullHeight));

  RUNTIME_EX_ASSERT(
      dstX <= dstFullWidth && dstX0 <= dstFullWidth && dstY <= dstFullHeight &&
          dstY0 <= dstFullHeight,
      "Error trying to blit fbos: dst bounds extend beyond the bounds of the fbo - "
      "startPt: [" +
          std::to_string(dstX) + ", " + std::to_string(dstY) + "], endPt: [" +
          std::to_string(dstX0) + ", " + std::to_string(dstY0) + "], dims: " +
          std::to_string(dstFullWidth) + "x" + std::to_string(dstFullHeight));

  ClearBufferMask mask;

  if (isSrcColor) {
    mask = GL_COLOR_BUFFER_BIT;
  } else {
    switch (srcAttachment) {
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
                         std::to_string(static_cast<int>(srcAttachment)));
    }
  }

  validateUsability(__FILE__, __LINE__);
  dstFbo.validateUsability(__FILE__, __LINE__);

  GLint currReadBuffer, currReadFbo;
  GLint currDrawBuffer, currDrawFbo;
  GLint srcFboId = static_cast<GLint>(_fbo);
  GLint dstFboId = static_cast<GLint>(dstFbo.getResourceHandle());
  bool bindSrc, bindDst;

  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &currReadFbo));
  bindSrc = (currReadFbo != srcFboId);
  if (bindSrc) {
    MAPD_CHECK_GL_ERROR(glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFboId));
  }
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_READ_BUFFER, &currReadBuffer));

  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &currDrawFbo));
  bindDst = (currDrawFbo != dstFboId);
  if (bindDst) {
    MAPD_CHECK_GL_ERROR(glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dstFboId));
  }
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_DRAW_BUFFER, &currDrawBuffer));

  MAPD_CHECK_GL_ERROR(glReadBuffer(framebufferAttachmentToGLEnum(srcAttachment)));
  MAPD_CHECK_GL_ERROR(glDrawBuffer(framebufferAttachmentToGLEnum(dstAttachment)));

  MAPD_CHECK_GL_ERROR(glBlitFramebuffer(srcX,
                                        srcY,
                                        srcX0,
                                        srcY0,
                                        dstX,
                                        dstY,
                                        dstX0,
                                        dstY0,
                                        mask,
                                        samplerFilterModeToGLEnum(filter)));

  GLenum err = glGetError();

  if (currReadBuffer != static_cast<GLint>(srcAttachment)) {
    MAPD_CHECK_GL_ERROR(glReadBuffer(static_cast<GLenum>(currReadBuffer)));
  }

  if (bindSrc) {
    MAPD_CHECK_GL_ERROR(glBindFramebuffer(GL_READ_FRAMEBUFFER, currReadFbo));
  }

  if (currDrawBuffer != static_cast<GLint>(dstAttachment)) {
    MAPD_CHECK_GL_ERROR(glDrawBuffer(static_cast<GLenum>(currDrawBuffer)));
  }

  if (bindDst) {
    MAPD_CHECK_GL_ERROR(glBindFramebuffer(GL_DRAW_FRAMEBUFFER, currDrawFbo));
  }

  RUNTIME_EX_ASSERT(err == GL_NO_ERROR,
                    "Error trying to blit framebuffers: " + getGLErrorStr(err));
}

void GLFramebuffer::copyPixelsToBoundPixelBuffer(const Attachment attachment,
                                                 const uint32_t startx,
                                                 const uint32_t starty,
                                                 const uint32_t width,
                                                 const uint32_t height,
                                                 const uint64_t offsetBytes,
                                                 const PixelFormat pixelFormat) {
  // TODO(croot): should we worry about which context here? Or is always defaulting to
  // the parent context ok? If it isn't, we either need to pass the context as a default
  // argument, or supply an api to the context directly, which will then call this
  // function which would be private.

  RUNTIME_EX_ASSERT(_attachmentMgr.hasAttachment(attachment),
                    "Error trying to read pixels from fbo attachment " +
                        std::to_string(static_cast<int>(attachment)) +
                        ". Attachment doesn't exist.");

  validateUsability(__FILE__, __LINE__);

  GLPixelBuffer2dShPtr pbo = getOpenGLContext(this).getBoundWritePixelBuffer();

  RUNTIME_EX_ASSERT(pbo != nullptr,
                    "No bound write pixel buffer. Cannot copy pixels to pixel buffer.");

  GLint currReadBuffer, currReadFbo;

  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &currReadFbo));
  bool fboBind = (currReadFbo != static_cast<GLint>(_fbo));
  if (fboBind) {
    MAPD_CHECK_GL_ERROR(glBindFramebuffer(GL_READ_FRAMEBUFFER, _fbo));
  }

  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_READ_BUFFER, &currReadBuffer));
  MAPD_CHECK_GL_ERROR(glReadBuffer(framebufferAttachmentToGLEnum(attachment)));

  const auto& glPixelFormat = pixelFormatToGLEnum(pixelFormat);
  MAPD_CHECK_GL_ERROR(glReadPixels(startx,
                                   starty,
                                   width,
                                   height,
                                   glPixelFormat.pixelFormat,
                                   glPixelFormat.pixelType,
                                   BUFFER_OFFSET(offsetBytes)));

  if (currReadBuffer != static_cast<GLint>(attachment)) {
    MAPD_CHECK_GL_ERROR(glReadBuffer(static_cast<GLenum>(currReadBuffer)));
  }

  if (fboBind) {
    MAPD_CHECK_GL_ERROR(glBindFramebuffer(GL_READ_FRAMEBUFFER, currReadFbo));
  }
}

void GLFramebuffer::resize(uint32_t width, uint32_t height) {
  // TODO(croot): should we worry about which device context here? Or is always defaulting
  // to the parent context ok?

  auto const& allAttachments = _attachmentMgr.getAllAttachments();
  for (auto const& attachment : allAttachments) {
    _attachmentMgr.getAttachmentTexture(attachment)->resize(width, height);
  }
}

AttachmentManager& GLFramebuffer::getAttachmentManager() const {
  return _attachmentMgr;
}

void GLFramebuffer::activateEnabledAttachmentsForDrawing() {
  std::vector<gl::GLenum> activeColorAttachments;

  auto enabledColorAttachments = _attachmentMgr.getEnabledColorAttachments();
  for (auto const& enabledColorAttachment : enabledColorAttachments) {
    activeColorAttachments.push_back(
        framebufferAttachmentToGLEnum(enabledColorAttachment));
  }

  if (!activeColorAttachments.size()) {
    activeColorAttachments.push_back(GL_NONE);
  }

  MAPD_CHECK_GL_ERROR(
      glDrawBuffers(activeColorAttachments.size(), &activeColorAttachments[0]));
}

}  // namespace GL
}  // namespace GfxDriver
