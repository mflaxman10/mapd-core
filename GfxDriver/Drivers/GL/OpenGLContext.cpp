#include <glbinding/Binding.h>
#include <glbinding/gl/gl.h>

#include <Shared/scope.h>

#include "../../Colors/ColorRGBA.h"
#include "../../RenderError.h"
#include "GLProfiler.h"
#include "GLResourceManager.h"
#include "OpenGLContext.h"
#include "Resources/GLFramebuffer.h"

#include "../../DriverInstance.h"

#include <array>
#include <thread>

using namespace gl;

namespace GfxDriver {
namespace GL {

OpenGLContext* OpenGLContext::getGLFromDevice(const DeviceContext& deviceContext) {
  return const_cast<OpenGLContext*>(dynamic_cast<const OpenGLContext*>(&deviceContext));
}

OpenGLContext::OpenGLContext(const BaseDriver& driver, const RendererSettings& settings)
    : DeviceContext(settings), _bindState() {}

OpenGLContext::~OpenGLContext() {
  // destroy empty VAO (with this context active)
  if (_emptyVAO) {
    DeviceContext::ContextGuard ctx_guard(this, true);
    MAPD_CHECK_GL_ERROR(glDeleteVertexArrays(1, &_emptyVAO));
  }
}

GLResourceManager& OpenGLContext::getResourceManager() const {
  RUNTIME_EX_ASSERT(
      _glRsrcMgrPtr != nullptr,
      "OpenGLContext has not been properly created. Cannot get resource manager.");
  return *_glRsrcMgrPtr;
}

void OpenGLContext::setClearColor(const ColorRGBA& color) const {
  setClearColor(color.r(), color.g(), color.b(), color.a());
}

void OpenGLContext::setClearColor(const std::array<float, 4>& color) const {
  setClearColor(color[0], color[1], color[2], color[3]);
}

void OpenGLContext::setClearColor(const float r,
                                  const float g,
                                  const float b,
                                  const float a) const {
  MAPD_CHECK_GL_ERROR(glClearColor(r, g, b, a));
}

void OpenGLContext::setClearDepth(const float depth) const {
  MAPD_CHECK_GL_ERROR(glClearDepthf(depth));
}

void OpenGLContext::clearColorAttachment(const ColorRGBA& color,
                                         const int32_t drawBufferId) {
  clearColorAttachment(color.getColorArray(), drawBufferId);
}

void OpenGLContext::clearColorAttachment(const std::array<int, 4>& values,
                                         const int32_t drawBufferId) {
  MAPD_CHECK_GL_ERROR(glClearBufferiv(GL_COLOR, drawBufferId, &values[0]));
}

void OpenGLContext::clearColorAttachment(const std::array<unsigned, 4>& values,
                                         const int32_t drawBufferId) {
  MAPD_CHECK_GL_ERROR(glClearBufferuiv(GL_COLOR, drawBufferId, &values[0]));
}

void OpenGLContext::clearColorAttachment(const std::array<float, 4>& values,
                                         const int32_t drawBufferId) {
  MAPD_CHECK_GL_ERROR(glClearBufferfv(GL_COLOR, drawBufferId, &values[0]));
}

void OpenGLContext::clearDepthAttachment(const float depth) {
  MAPD_CHECK_GL_ERROR(glClearBufferfv(GL_DEPTH, 0, &depth));
}

void OpenGLContext::clearStencilAttachment(const int32_t stencil) {
  MAPD_CHECK_GL_ERROR(glClearBufferiv(GL_STENCIL, 0, &stencil));
}

void OpenGLContext::clearDepthAndStencil(const float depth, const int32_t stencil) {
  MAPD_CHECK_GL_ERROR(glClearBufferfi(GL_DEPTH_STENCIL, 0, depth, stencil));
}

void OpenGLContext::clearColor() const {
  MAPD_CHECK_GL_ERROR(glClear(GL_COLOR_BUFFER_BIT));
}

void OpenGLContext::clearDepth() const {
  MAPD_CHECK_GL_ERROR(glClear(GL_DEPTH_BUFFER_BIT));
}

void OpenGLContext::clearAll() const {
  MAPD_CHECK_GL_ERROR(
      glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT));
}

void OpenGLContext::setColorMask(const bool writeRed,
                                 const bool writeGreen,
                                 const bool writeBlue,
                                 const bool writeAlpha,
                                 const int32_t drawBufferId) {
  if (drawBufferId >= 0) {
    MAPD_CHECK_GL_ERROR(
        glColorMaski(drawBufferId, writeRed, writeGreen, writeBlue, writeAlpha));
  } else {
    MAPD_CHECK_GL_ERROR(glColorMask(writeRed, writeGreen, writeBlue, writeAlpha));
  }
}

void OpenGLContext::setDepthMask(const bool writeDepth) {
  MAPD_CHECK_GL_ERROR(glDepthMask(writeDepth));
}

void OpenGLContext::setDepthFunc(const GLenum func) {
  MAPD_CHECK_GL_ERROR(glDepthFunc(func));
}

void OpenGLContext::setViewport(const uint32_t x,
                                const uint32_t y,
                                const uint32_t width,
                                const uint32_t height) {
  // TODO(croot): support indexed viewports?
  MAPD_CHECK_GL_ERROR(glViewport(x, y, width, height));
}

void OpenGLContext::setViewport(const Objects::Viewport& viewport) {
  // TODO(croot): support indexed viewports?
  MAPD_CHECK_GL_ERROR(glViewport(
      viewport.getXPos(), viewport.getYPos(), viewport.getWidth(), viewport.getHeight()));
}

Objects::Viewport OpenGLContext::getViewport() const {
  // TODO(croot): support indexed viewports?

  std::array<int32_t, 4> data;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_VIEWPORT, &data[0]));

  return Objects::Viewport(data);
}

void OpenGLContext::enable(const GLenum attr) {
  MAPD_CHECK_GL_ERROR(glEnable(attr));
}

void OpenGLContext::disable(const GLenum attr) {
  MAPD_CHECK_GL_ERROR(glDisable(attr));
}

void OpenGLContext::setEnabled(const GLenum attr, const bool enabled) {
  if (enabled) {
    enable(attr);
  } else {
    disable(attr);
  }
}

void OpenGLContext::setBlendColor(const ColorRGBA& color) {
  setBlendColor(color.r(), color.g(), color.b(), color.a());
}

void OpenGLContext::setBlendColor(const std::array<float, 4>& color) {
  setBlendColor(color[0], color[1], color[2], color[3]);
}

void OpenGLContext::setBlendColor(const float r,
                                  const float g,
                                  const float b,
                                  const float a) {
  MAPD_CHECK_GL_ERROR(glBlendColor(r, g, b, a));
}

void OpenGLContext::setBlendFunc(const GLenum srcFactor,
                                 const GLenum dstFactor,
                                 const int32_t drawBufferId) {
  if (drawBufferId >= 0) {
    MAPD_CHECK_GL_ERROR(glBlendFunci(drawBufferId, srcFactor, dstFactor));
  } else {
    MAPD_CHECK_GL_ERROR(glBlendFunc(srcFactor, dstFactor));
  }
}

void OpenGLContext::setBlendFuncSeparate(const GLenum srcRGB,
                                         const GLenum dstRGB,
                                         const GLenum srcAlpha,
                                         const GLenum dstAlpha,
                                         const int32_t drawBufferId) {
  if (drawBufferId >= 0) {
    MAPD_CHECK_GL_ERROR(
        glBlendFuncSeparatei(drawBufferId, srcRGB, dstRGB, srcAlpha, dstAlpha));
  } else {
    MAPD_CHECK_GL_ERROR(glBlendFuncSeparate(srcRGB, dstRGB, srcAlpha, dstAlpha));
  }
}

void OpenGLContext::setBlendEquation(const GLenum mode, const int32_t drawBufferId) {
  if (drawBufferId >= 0) {
    MAPD_CHECK_GL_ERROR(glBlendEquationi(drawBufferId, mode));
  } else {
    MAPD_CHECK_GL_ERROR(glBlendEquation(mode));
  }
}

void OpenGLContext::setBlendEquationSeparate(const GLenum modeRGB,
                                             const GLenum modeAlpha,
                                             const int32_t drawBufferId) {
  if (drawBufferId >= 0) {
    MAPD_CHECK_GL_ERROR(glBlendEquationSeparatei(drawBufferId, modeRGB, modeAlpha));
  } else {
    MAPD_CHECK_GL_ERROR(glBlendEquationSeparate(modeRGB, modeAlpha));
  }
}

void OpenGLContext::setStencilOp(const gl::GLenum sfail,
                                 const gl::GLenum dpfail,
                                 const gl::GLenum dppass) {
  MAPD_CHECK_GL_ERROR(glStencilOp(sfail, dpfail, dppass));
}

void OpenGLContext::setStencilOpSeparate(const gl::GLenum face,
                                         const gl::GLenum sfail,
                                         const gl::GLenum dpfail,
                                         const gl::GLenum dppass) {
  MAPD_CHECK_GL_ERROR(glStencilOpSeparate(face, sfail, dpfail, dppass));
}

void OpenGLContext::setStencilFunc(const gl::GLenum func,
                                   const gl::GLint ref,
                                   const gl::GLuint mask) {
  MAPD_CHECK_GL_ERROR(glStencilFunc(func, ref, mask));
}

void OpenGLContext::setStencilFuncSeparate(const gl::GLenum face,
                                           const gl::GLenum func,
                                           const gl::GLint ref,
                                           const gl::GLuint mask) {
  MAPD_CHECK_GL_ERROR(glStencilFuncSeparate(face, func, ref, mask));
}

void OpenGLContext::setStencilMask(const gl::GLuint mask) {
  MAPD_CHECK_GL_ERROR(glStencilMask(mask));
}

void OpenGLContext::setStencilMaskSeparate(const gl::GLenum face, const gl::GLuint mask) {
  MAPD_CHECK_GL_ERROR(glStencilMaskSeparate(face, mask));
}

void OpenGLContext::setLineWidth(const float lineWidth) {
  MAPD_CHECK_GL_ERROR(glLineWidth(lineWidth));
}

void OpenGLContext::setMinSampleShading(const float minSampleShading) {
  MAPD_CHECK_GL_ERROR(glMinSampleShading(minSampleShading));
}

void OpenGLContext::bindResource(const GLResourceShPtr& rsrc) {
  _bindState.bindResource(rsrc);
}

void OpenGLContext::unbindAllTextureResources() {
  _bindState.unbindAllTextureResources();
}

void OpenGLContext::bindTexture2d(const GLTexture2dShPtr& texRsrc) {
  _bindState.bindTexture2d(texRsrc);
}

void OpenGLContext::bindTexture2dArray(const GLTexture2dArrayShPtr& texArrayRsrc) {
  _bindState.bindTexture2dArray(texArrayRsrc);
}

void OpenGLContext::bindVertexBuffer(const GLVertexBufferShPtr& vboRsrc) {
  _bindState.bindVertexBuffer(vboRsrc);
}

void OpenGLContext::bindFramebuffer(const GLFramebufferShPtr& fboRsrc,
                                    const FboBind bindType) {
  _bindState.bindFramebuffer(fboRsrc, bindType);
}

void OpenGLContext::bindShader(const GLShaderShPtr& shaderRsrc) {
  _bindState.bindShader(shaderRsrc);
}

void OpenGLContext::bindVertexArray(const GLVertexArrayShPtr& vaoRsrc) {
  _bindState.bindVertexArray(vaoRsrc);
}

void OpenGLContext::bindReadPixelBuffer(const GLPixelBuffer2dShPtr& pboRsrc) {
  _bindState.bindReadPixelBuffer(pboRsrc);
}

void OpenGLContext::bindWritePixelBuffer(const GLPixelBuffer2dShPtr& pboRsrc) {
  _bindState.bindWritePixelBuffer(pboRsrc);
}

void OpenGLContext::bindUniformBuffer(const GLUniformBufferShPtr& uboRsrc) {
  _bindState.bindUniformBuffer(uboRsrc);
}

void OpenGLContext::bindIndexBuffer(const GLIndexBufferShPtr& uboRsrc) {
  _bindState.bindIndexBuffer(uboRsrc);
}

void OpenGLContext::bindIndirectDrawBuffer(
    const GLIndirectDrawBufferShPtr& indirectRsrc) {
  _bindState.bindIndirectDrawBuffer(indirectRsrc);
}

void OpenGLContext::bindShaderStorageBuffer(const GLShaderStorageBufferShPtr& ssboRsrc) {
  _bindState.bindShaderStorageBuffer(ssboRsrc);
}

GLTexture2dShPtr OpenGLContext::getBoundTexture2d() const {
  return _bindState.getBoundTexture2d();
}

bool OpenGLContext::hasBoundTexture2d() const {
  return _bindState.hasBoundTexture2d();
}

GLTexture2dArrayShPtr OpenGLContext::getBoundTexture2dArray() const {
  return _bindState.getBoundTexture2dArray();
}

bool OpenGLContext::hasBoundTexture2dArray() const {
  return _bindState.hasBoundTexture2dArray();
}

GLVertexBufferShPtr OpenGLContext::getBoundVertexBuffer() const {
  return _bindState.getBoundVertexBuffer();
}

bool OpenGLContext::hasBoundVertexBuffer() const {
  return _bindState.hasBoundVertexBuffer();
}

GLFramebufferShPtr OpenGLContext::getBoundFramebuffer(const FboBind bindType) const {
  return _bindState.getBoundFramebuffer(bindType);
}

bool OpenGLContext::hasBoundFramebuffer(const FboBind bindType) const {
  return _bindState.hasBoundFramebuffer(bindType);
}

GLShaderShPtr OpenGLContext::getBoundShader() const {
  return _bindState.getBoundShader();
}

bool OpenGLContext::hasBoundShader() const {
  return _bindState.hasBoundShader();
}

GLVertexArrayShPtr OpenGLContext::getBoundVertexArray() const {
  return _bindState.getBoundVertexArray();
}

bool OpenGLContext::hasBoundVertexArray() const {
  return _bindState.hasBoundVertexArray();
}

GLPixelBuffer2dShPtr OpenGLContext::getBoundReadPixelBuffer() const {
  return _bindState.getBoundReadPixelBuffer();
}

bool OpenGLContext::hasBoundReadPixelBuffer() const {
  return _bindState.hasBoundReadPixelBuffer();
}

GLPixelBuffer2dShPtr OpenGLContext::getBoundWritePixelBuffer() const {
  return _bindState.getBoundWritePixelBuffer();
}

bool OpenGLContext::hasBoundWritePixelBuffer() const {
  return _bindState.hasBoundWritePixelBuffer();
}

GLUniformBufferShPtr OpenGLContext::getBoundUniformBuffer() const {
  return _bindState.getBoundUniformBuffer();
}

bool OpenGLContext::hasBoundUniformBuffer() const {
  return _bindState.hasBoundUniformBuffer();
}

GLIndexBufferShPtr OpenGLContext::getBoundIndexBuffer() const {
  return _bindState.getBoundIndexBuffer();
}

bool OpenGLContext::hasBoundIndexBuffer() const {
  return _bindState.hasBoundIndexBuffer();
}

GLIndirectDrawBufferShPtr OpenGLContext::getBoundIndirectDrawBuffer() const {
  return _bindState.getBoundIndirectDrawBuffer();
}

bool OpenGLContext::hasBoundIndirectDrawBuffer() const {
  return _bindState.hasBoundIndirectDrawBuffer();
}

GLIndirectDrawVertexBufferShPtr OpenGLContext::getBoundIndirectDrawVertexBuffer() const {
  return _bindState.getBoundIndirectDrawVertexBuffer();
}

bool OpenGLContext::hasBoundIndirectDrawVertexBuffer() const {
  return _bindState.hasBoundIndirectDrawVertexBuffer();
}

GLIndirectDrawIndexBufferShPtr OpenGLContext::getBoundIndirectDrawIndexBuffer() const {
  return _bindState.getBoundIndirectDrawIndexBuffer();
}

bool OpenGLContext::hasBoundIndirectDrawIndexBuffer() const {
  return _bindState.hasBoundIndirectDrawIndexBuffer();
}

GLShaderStorageBufferShPtr OpenGLContext::getBoundShaderStorageBuffer() const {
  return _bindState.getBoundShaderStorageBuffer();
}

bool OpenGLContext::hasBoundShaderStorageBuffer() const {
  return _bindState.hasBoundShaderStorageBuffer();
}

void OpenGLContext::drawVertexBuffers(const GLenum primitiveMode,
                                      const uint32_t startIndex,
                                      int32_t numItemsToDraw,
                                      const GLBufferLayoutShPtr& layoutPtr) {
  GLResourceShPtr vertRsrc = getBoundVertexArray();
  if (!vertRsrc) {
    vertRsrc = getBoundVertexBuffer();
  }
  RUNTIME_EX_ASSERT(vertRsrc && vertRsrc->isUsable(),
                    "An active and usable vertex buffer or vertex array object needs to "
                    "be bound to the renderer to draw vertices");

  if (numItemsToDraw < 0) {
    if (vertRsrc->getResourceType() == GLResourceType::VERTEXARRAY) {
      auto vao = std::dynamic_pointer_cast<GLVertexArray>(vertRsrc);
      CHECK(vao);
      numItemsToDraw = vao->numVertices();
    } else {
      auto vbo = std::dynamic_pointer_cast<GLVertexBuffer>(vertRsrc);
      CHECK(vbo);
      numItemsToDraw = vbo->numVertices(layoutPtr);
    }
  }

  MAPD_CHECK_GL_ERROR(glDrawArrays(primitiveMode, startIndex, numItemsToDraw));
}

void OpenGLContext::drawIndirectVertexBuffers(const GLenum primitiveMode,
                                              const uint32_t startIndex,
                                              int32_t numItemsToDraw) {
  GLIndirectDrawVertexBufferShPtr indirectBuffer = getBoundIndirectDrawVertexBuffer();
  CHECK(indirectBuffer != nullptr &&
        indirectBuffer->getResourceType() ==
            GLResourceType::INDIRECT_DRAW_VERTEX_BUFFER &&
        (hasBoundVertexBuffer() || hasBoundVertexArray()));

  if (numItemsToDraw < 0) {
    numItemsToDraw = indirectBuffer->numItems();
  }

  MAPD_CHECK_GL_ERROR(glMultiDrawArraysIndirect(
      primitiveMode,
      BUFFER_OFFSET(startIndex * indirectBuffer->getStructByteSize()),
      numItemsToDraw,
      0));
}

void OpenGLContext::drawInstancedVertexBuffers(GLenum primitiveMode,
                                               const uint32_t startInstancedIndex,
                                               int32_t numItemsToDrawInstanced,
                                               const uint32_t startInstancesIndex,
                                               int32_t numInstances) {
  GLResourceShPtr vertRsrc = getBoundVertexArray();
  if (!vertRsrc) {
    vertRsrc = getBoundVertexBuffer();
  }
  RUNTIME_EX_ASSERT(vertRsrc && vertRsrc->isUsable(),
                    "An active and usable vertex buffer or vertex array object needs to "
                    "be bound to the renderer to "
                    "draw instanced vertices");

  if (numItemsToDrawInstanced < 0 || numInstances < 0) {
    RUNTIME_EX_ASSERT(vertRsrc->getResourceType() == GLResourceType::VERTEXARRAY,
                      "Automatically determining the number of vertices and instances to "
                      "draw is only supported when a "
                      "vertex array object is bound.");
    auto vao = std::dynamic_pointer_cast<GLVertexArray>(vertRsrc);
    CHECK(vao);
    if (numItemsToDrawInstanced < 0) {
      numItemsToDrawInstanced = vao->numVertices();
    }
    if (numInstances < 0) {
      numInstances = vao->numInstances();
    }
  }

  // TODO(croot): This assumes a glVertexAttribDivisor of 1
  // Should we generalize this somehow for other vertex attrib divisors?
  MAPD_CHECK_GL_ERROR(glDrawArraysInstancedBaseInstance(primitiveMode,
                                                        startInstancedIndex,
                                                        numItemsToDrawInstanced,
                                                        numInstances,
                                                        startInstancesIndex));
}

void OpenGLContext::drawIndexBuffers(const GLenum primitiveMode,
                                     const uint32_t startIndex,
                                     int32_t numItemsToDraw) {
  GLIndexBufferShPtr ibo;
  auto vao = getBoundVertexArray();
  if (vao) {
    ibo = vao->getLastBoundIbo();
  }
  if (!ibo) {
    ibo = getBoundIndexBuffer();
  }
  RUNTIME_EX_ASSERT(ibo && ibo->isUsable(),
                    "An active and usable index buffer or vertex array object with an "
                    "index buffer needs to be bound "
                    "to the renderer to draw index buffers");

  // TODO(croot): check for a bound vbo as well?

  if (numItemsToDraw < 0) {
    numItemsToDraw = ibo->numItems();
  }

  MAPD_CHECK_GL_ERROR(
      glDrawElements(primitiveMode,
                     numItemsToDraw,
                     static_cast<GLenum>(ibo->getIndexType()),
                     BUFFER_OFFSET(startIndex * ibo->getIndexTypeByteSize())));
}

void OpenGLContext::drawIndirectIndexBuffers(const GLenum primitiveMode,
                                             const uint32_t startIndex,
                                             int32_t numItemsToDraw) {
  GLIndirectDrawIndexBufferShPtr indirectBuffer = getBoundIndirectDrawIndexBuffer();
  GLIndexBufferShPtr ibo;
  auto vao = getBoundVertexArray();
  if (vao) {
    ibo = vao->getLastBoundIbo();
  }
  if (!ibo) {
    ibo = getBoundIndexBuffer();
  }

  CHECK(indirectBuffer);
  CHECK(indirectBuffer->getResourceType() == GLResourceType::INDIRECT_DRAW_INDEX_BUFFER);
  CHECK(ibo) << "has vao: " << (vao ? "true" : "false");

  if (numItemsToDraw < 0) {
    numItemsToDraw = indirectBuffer->numItems();
  }

  MAPD_CHECK_GL_ERROR(glMultiDrawElementsIndirect(
      primitiveMode,
      static_cast<GLenum>(ibo->getIndexType()),
      BUFFER_OFFSET(startIndex * indirectBuffer->getStructByteSize()),
      numItemsToDraw,
      0));
}

void OpenGLContext::drawInstancedIndexBuffers(const GLenum primitiveMode,
                                              const uint32_t startInstancedIndex,
                                              int32_t numItemsToDrawInstanced,
                                              const uint32_t startInstancesIndex,
                                              int32_t numInstances) {
  GLIndexBufferShPtr ibo;
  auto vao = getBoundVertexArray();
  if (vao) {
    ibo = vao->getLastBoundIbo();
  }
  if (!ibo) {
    ibo = getBoundIndexBuffer();
  }
  CHECK(ibo != nullptr);

  if (numItemsToDrawInstanced < 0) {
    numItemsToDrawInstanced = ibo->numItems();
  }

  if (numInstances < 0) {
    RUNTIME_EX_ASSERT(vao,
                      "Automatically determining the number of instances to draw is only "
                      "supported when a vertex array "
                      "object is bound");
    numInstances = vao->numInstances();
  }

  // TODO(croot): This assumes a glVertexAttribDivisor of 1
  // Should we generalize this somehow for other vertex attrib divisors?
  MAPD_CHECK_GL_ERROR(glDrawElementsInstancedBaseInstance(
      primitiveMode,
      numItemsToDrawInstanced,
      static_cast<GLenum>(ibo->getIndexType()),
      BUFFER_OFFSET(startInstancedIndex * ibo->getIndexTypeByteSize()),
      numInstances,
      startInstancesIndex));
}

void OpenGLContext::drawFullscreenQuad() {
  // fetch the raw current bindings
  GLint vbo_id = 0;
  GLint ibo_id = 0;
  GLint vao_id = 0;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &vbo_id));
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &ibo_id));
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao_id));

  // restore at all costs
  ScopeGuard restore_bindings = [&]() {
    // restore the raw previous bindings (if any)
    MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ARRAY_BUFFER, vbo_id));
    MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo_id));
    MAPD_CHECK_GL_ERROR(glBindVertexArray(vao_id));
  };

  // lazy-create the local empty VAO to use
  if (_emptyVAO == gl::GL_NONE) {
    MAPD_CHECK_GL_ERROR(glGenVertexArrays(1, &_emptyVAO));
    CHECK(_emptyVAO != GL_NONE);
  }

  // clear the raw vertex and index bindings
  MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ARRAY_BUFFER, 0));
  MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));

  // draw the triangle with the local empty VAO bound manually
  MAPD_CHECK_GL_ERROR(glBindVertexArray(_emptyVAO));
  MAPD_CHECK_GL_ERROR(glDrawArrays(GL_TRIANGLES, 0, 3));

  // original state will be restored by the ScopeGuard
}

void OpenGLContext::getReadFramebufferPixels(const GLenum readBuffer,
                                             const uint32_t startx,
                                             const uint32_t starty,
                                             const uint32_t width,
                                             const uint32_t height,
                                             const GLenum format,
                                             const GLenum type,
                                             GLvoid* data) {
  // TODO(croot): validate that this renderer is active on the current thread
  // Such a test could be made into a macro and is only activated in debug
  // mode which might be a reasonable option to keep such checks from
  // bogging the pipe down.
  // validateActiveRenderer();

  GLint currReadBuffer;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_READ_BUFFER, &currReadBuffer));
  MAPD_CHECK_GL_ERROR(glReadBuffer(readBuffer));
  MAPD_CHECK_GL_ERROR(glReadPixels(startx, starty, width, height, format, type, data));

  if (currReadBuffer != static_cast<GLint>(readBuffer)) {
    MAPD_CHECK_GL_ERROR(glReadBuffer(static_cast<GLenum>(currReadBuffer)));
  }
}

void OpenGLContext::getTexture2dPixels(const GLTexture2dShPtr& texturePtr,
                                       const uint32_t width,
                                       const uint32_t height,
                                       const GLenum format,
                                       const GLenum type,
                                       GLsizei numBytes,
                                       GLvoid* data) {
  RUNTIME_EX_ASSERT(texturePtr->getNumSamples() == 1,
                    "Cannot get pixels of bound 2D texture. It is a multi-sample "
                    "texture. Can only get pixels of a  "
                    "multi-sampled texture when attached to an FBO");

  uint32_t texWidth = texturePtr->getWidth();
  uint32_t texHeight = texturePtr->getHeight();
  RUNTIME_EX_ASSERT(width == texWidth && height == texHeight,
                    "Cannot get pixels of bound 2D texture. Resolution of output data "
                    "does not match the resolution of "
                    "the bound texture: (" +
                        std::to_string(width) + "x" + std::to_string(height) + " != " +
                        std::to_string(texWidth) + "x" + std::to_string(texHeight) + ")");

  // TODO(croot): expose mipmap level

  // TODO(croot): check the format & type passed as arguments vs format/type of the
  // texture? I think a check like that could be useful, but would that limit usage
  // somehow?
  MAPD_CHECK_GL_ERROR(
      glGetTextureImage(texturePtr->getId(), 0, format, type, numBytes, data));
}

void OpenGLContext::_createResourceManager() {
  _glRsrcMgrPtr = std::make_unique<GLResourceManager>(*this);
}

void OpenGLContext::_cleanupResources() {
  ScopeGuard enforce_ctx_deactivate = [this] {
    // since this method should only be called during destruction,
    // we need to make sure that this context is deactivated on the
    // thread once all the resources are destroyed.
    if (isActiveOnCurrentThread()) {
      makeInactive();
    }
  };
  // need to make ourselves current to cleanup resources
  DeviceContext::ContextGuard ctx_guard(this, true);
  _glRsrcMgrPtr->_cleanupResources();
  ::glbinding::Binding::releaseCurrentContext();

  // TODO(scb) at this point we are in limbo state. We should just delete
  // the entire context and recreate it if needed.
}

void OpenGLContext::flush() {
  MAPD_CHECK_GL_ERROR(glFlush());
}

void OpenGLContext::finish() {
  MAPD_CHECK_GL_ERROR(glFinish());
}

void OpenGLContext::enableDebugging(GLDEBUGPROC callback,
                                    void* userParam,
                                    bool synchronous) {
  MAPD_CHECK_GL_ERROR(glDebugMessageCallback(callback, userParam));
  MAPD_CHECK_GL_ERROR(glEnable(GL_DEBUG_OUTPUT));
  if (synchronous) {
    MAPD_CHECK_GL_ERROR(glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS));
  } else {
    MAPD_CHECK_GL_ERROR(glDisable(GL_DEBUG_OUTPUT_SYNCHRONOUS));
  }
}

void OpenGLContext::enableProfiling() {
#if GLRENDERER_PROFILE_MODE != GLRENDERER_PROFILE_NONE
  if (!_glProfilerPtr) {
    _glProfilerPtr = std::make_shared<GfxDriver::GL::GLProfiler>("OpenGLContext::");
  }
#endif
}

GLProfilerShPtr OpenGLContext::getProfiler() {
  return _glProfilerPtr;
}

/**
 * TEMPLATE SPECIALIZATIONS
 */

void OpenGLContext::TypeToGLGetSelector<bool>::getFunc(const GLenum pname,
                                                       gltype* params) {
  MAPD_CHECK_GL_ERROR(glGetBooleanv(pname, params));
}

void OpenGLContext::TypeToGLGetSelector<bool>::getIndexedFunc(const GLenum pname,
                                                              const int32_t index,
                                                              gltype* data) {
  MAPD_CHECK_GL_ERROR(glGetBooleani_v(pname, index, data));
}

void OpenGLContext::TypeToGLGetSelector<int32_t>::getFunc(const GLenum pname,
                                                          gltype* params) {
  MAPD_CHECK_GL_ERROR(glGetIntegerv(pname, params));
}

void OpenGLContext::TypeToGLGetSelector<int32_t>::getIndexedFunc(const GLenum pname,
                                                                 const int32_t index,
                                                                 gltype* data) {
  MAPD_CHECK_GL_ERROR(glGetIntegeri_v(pname, index, data));
}

void OpenGLContext::TypeToGLGetSelector<float>::getFunc(const GLenum pname,
                                                        gltype* params) {
  MAPD_CHECK_GL_ERROR(glGetFloatv(pname, params));
}

void OpenGLContext::TypeToGLGetSelector<float>::getIndexedFunc(const GLenum pname,
                                                               const int32_t index,
                                                               gltype* data) {
  MAPD_CHECK_GL_ERROR(glGetFloati_v(pname, index, data));
}

void OpenGLContext::TypeToGLGetSelector<double>::getFunc(const GLenum pname,
                                                         gltype* params) {
  MAPD_CHECK_GL_ERROR(glGetDoublev(pname, params));
}

void OpenGLContext::TypeToGLGetSelector<double>::getIndexedFunc(const GLenum pname,
                                                                const int32_t index,
                                                                gltype* data) {
  MAPD_CHECK_GL_ERROR(glGetDoublei_v(pname, index, data));
}

void OpenGLContext::TypeToGLGetSelector<int64_t>::getFunc(const GLenum pname,
                                                          gltype* params) {
  MAPD_CHECK_GL_ERROR(glGetInteger64v(pname, params));
}

void OpenGLContext::TypeToGLGetSelector<int64_t>::getIndexedFunc(const GLenum pname,
                                                                 const int32_t index,
                                                                 gltype* data) {
  MAPD_CHECK_GL_ERROR(glGetInteger64i_v(pname, index, data));
}

void OpenGLContext::TypeToGLGetSelector<GLenum>::getFunc(const GLenum pname,
                                                         gltype* params) {
  MAPD_CHECK_GL_ERROR(glGetIntegerv(pname, params));
}

void OpenGLContext::TypeToGLGetSelector<GLenum>::getIndexedFunc(const GLenum pname,
                                                                const int32_t index,
                                                                gltype* data) {
  MAPD_CHECK_GL_ERROR(glGetIntegeri_v(pname, index, data));
}

}  // namespace GL
}  // namespace GfxDriver
