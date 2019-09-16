#include "GfxDriver/Drivers/GL/OpenGLContext.h"

#include <array>
#include <thread>

#include <glbinding/Binding.h>
#include <glbinding/gl/gl.h>

#include "GfxDriver/Colors/ColorRGBA.h"
#include "GfxDriver/DriverInstance.h"
#include "GfxDriver/Drivers/GL/GLProfiler.h"
#include "GfxDriver/Drivers/GL/GLResourceManager.h"
#include "GfxDriver/Drivers/GL/Pipeline/GLMaterial.h"
#include "GfxDriver/Drivers/GL/Resources/GLFramebuffer.h"
#include "GfxDriver/Drivers/GL/Resources/GLIndirectDrawBuffer.h"
#include "GfxDriver/Drivers/GL/Resources/GLVertexArray.h"
#include "GfxDriver/Drivers/GL/Resources/GLVertexBuffer.h"
#include "GfxDriver/RenderError.h"
#include "Shared/scope.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

OpenGLContext* OpenGLContext::getGLFromDevice(const DeviceContext& device_context) {
  return const_cast<OpenGLContext*>(dynamic_cast<const OpenGLContext*>(&device_context));
}

OpenGLContext::OpenGLContext(const BaseDriver& driver, DeviceId gpu_id)
    : DeviceContext(driver, gpu_id), bind_state_() {}

OpenGLContext::~OpenGLContext() {}

ResourceManager& OpenGLContext::getResourceManager() const {
  RUNTIME_EX_ASSERT(
      gl_resource_mgr_ != nullptr,
      "OpenGLContext has not been properly created. Cannot get resource manager.");
  return *gl_resource_mgr_;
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

void OpenGLContext::clearStencilAttachment(const int32_t stencil) {
  MAPD_CHECK_GL_ERROR(glClearBufferiv(GL_STENCIL, 0, &stencil));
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

void OpenGLContext::setColorMask(const bool write_red,
                                 const bool write_green,
                                 const bool write_blue,
                                 const bool write_alpha,
                                 const int32_t draw_buffer_id) {
  if (draw_buffer_id >= 0) {
    MAPD_CHECK_GL_ERROR(
        glColorMaski(draw_buffer_id, write_red, write_green, write_blue, write_alpha));
  } else {
    MAPD_CHECK_GL_ERROR(glColorMask(write_red, write_green, write_blue, write_alpha));
  }
}

void OpenGLContext::setDepthMask(const bool write_depth) {
  MAPD_CHECK_GL_ERROR(glDepthMask(write_depth));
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

void OpenGLContext::setBlendFunc(const GLenum src_factor,
                                 const GLenum dst_factor,
                                 const int32_t draw_buffer_id) {
  if (draw_buffer_id >= 0) {
    MAPD_CHECK_GL_ERROR(glBlendFunci(draw_buffer_id, src_factor, dst_factor));
  } else {
    MAPD_CHECK_GL_ERROR(glBlendFunc(src_factor, dst_factor));
  }
}

void OpenGLContext::setBlendFuncSeparate(const GLenum src_rgb,
                                         const GLenum dst_rgb,
                                         const GLenum src_alpha,
                                         const GLenum dst_alpha,
                                         const int32_t draw_buffer_id) {
  if (draw_buffer_id >= 0) {
    MAPD_CHECK_GL_ERROR(
        glBlendFuncSeparatei(draw_buffer_id, src_rgb, dst_rgb, src_alpha, dst_alpha));
  } else {
    MAPD_CHECK_GL_ERROR(glBlendFuncSeparate(src_rgb, dst_rgb, src_alpha, dst_alpha));
  }
}

void OpenGLContext::setBlendEquation(const GLenum mode, const int32_t draw_buffer_id) {
  if (draw_buffer_id >= 0) {
    MAPD_CHECK_GL_ERROR(glBlendEquationi(draw_buffer_id, mode));
  } else {
    MAPD_CHECK_GL_ERROR(glBlendEquation(mode));
  }
}

void OpenGLContext::setBlendEquationSeparate(const GLenum mode_rgb,
                                             const GLenum mode_alpha,
                                             const int32_t draw_buffer_id) {
  if (draw_buffer_id >= 0) {
    MAPD_CHECK_GL_ERROR(glBlendEquationSeparatei(draw_buffer_id, mode_rgb, mode_alpha));
  } else {
    MAPD_CHECK_GL_ERROR(glBlendEquationSeparate(mode_rgb, mode_alpha));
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

void OpenGLContext::unbindAllTextureResources() {
  bind_state_.unbindAllTextureResources();
}

void OpenGLContext::bindTexture2d(const Texture2d* texture) {
  bind_state_.bindTexture2d(texture);
}

void OpenGLContext::bindTexture2dArray(const Texture2dArray* texture_array) {
  bind_state_.bindTexture2dArray(texture_array);
}

void OpenGLContext::bindVertexBuffer(const Buffer* vbo) {
  bind_state_.bindVertexBuffer(vbo);
}

void OpenGLContext::bindFramebuffer(const Framebuffer* fbo) {
  bind_state_.bindFramebuffer(fbo);
}

// DEPRECATE!
// should now only be called from GLRM::destroyShader with nullptr
void OpenGLContext::bindShader(const Shader* shader) {
  CHECK(shader == nullptr);
  bind_state_.bindShader(shader);
}

void OpenGLContext::bindVertexArray(const GLVertexArray* vao) {
  bind_state_.bindVertexArray(vao);
}

void OpenGLContext::bindReadPixelBuffer(const Buffer* pbo) {
  bind_state_.bindReadPixelBuffer(pbo);
}

void OpenGLContext::bindWritePixelBuffer(const Buffer* pbo) {
  bind_state_.bindWritePixelBuffer(pbo);
}

void OpenGLContext::bindUniformBuffer(const Buffer* ubo) {
  bind_state_.bindUniformBuffer(ubo);
}

void OpenGLContext::bindIndexBuffer(const Buffer* ubo) {
  bind_state_.bindIndexBuffer(ubo);
}

void OpenGLContext::bindIndirectDrawBuffer(const Buffer* indirect) {
  bind_state_.bindIndirectDrawBuffer(indirect);
}

void OpenGLContext::bindShaderStorageBuffer(const Buffer* ssbo) {
  bind_state_.bindShaderStorageBuffer(ssbo);
}

const Texture2d* OpenGLContext::getBoundTexture2d() const {
  return bind_state_.getBoundTexture2d();
}

bool OpenGLContext::hasBoundTexture2d() const {
  return bind_state_.hasBoundTexture2d();
}

const Texture2dArray* OpenGLContext::getBoundTexture2dArray() const {
  return bind_state_.getBoundTexture2dArray();
}

bool OpenGLContext::hasBoundTexture2dArray() const {
  return bind_state_.hasBoundTexture2dArray();
}

const Buffer* OpenGLContext::getBoundVertexBuffer() const {
  return bind_state_.getBoundVertexBuffer();
}

bool OpenGLContext::hasBoundVertexBuffer() const {
  return bind_state_.hasBoundVertexBuffer();
}

const Framebuffer* OpenGLContext::getBoundFramebuffer() const {
  return bind_state_.getBoundFramebuffer();
}

bool OpenGLContext::hasBoundFramebuffer() const {
  return bind_state_.hasBoundFramebuffer();
}

const Shader* OpenGLContext::getBoundShader() const {
  return bind_state_.getBoundShader();
}

bool OpenGLContext::hasBoundShader() const {
  return bind_state_.hasBoundShader();
}

const GLVertexArray* OpenGLContext::getBoundVertexArray() const {
  return bind_state_.getBoundVertexArray();
}

bool OpenGLContext::hasBoundVertexArray() const {
  return bind_state_.hasBoundVertexArray();
}

const Buffer* OpenGLContext::getBoundReadPixelBuffer() const {
  return bind_state_.getBoundReadPixelBuffer();
}

bool OpenGLContext::hasBoundReadPixelBuffer() const {
  return bind_state_.hasBoundReadPixelBuffer();
}

const Buffer* OpenGLContext::getBoundWritePixelBuffer() const {
  return bind_state_.getBoundWritePixelBuffer();
}

bool OpenGLContext::hasBoundWritePixelBuffer() const {
  return bind_state_.hasBoundWritePixelBuffer();
}

const Buffer* OpenGLContext::getBoundUniformBuffer() const {
  return bind_state_.getBoundUniformBuffer();
}

bool OpenGLContext::hasBoundUniformBuffer() const {
  return bind_state_.hasBoundUniformBuffer();
}

const Buffer* OpenGLContext::getBoundIndexBuffer() const {
  return bind_state_.getBoundIndexBuffer();
}

bool OpenGLContext::hasBoundIndexBuffer() const {
  return bind_state_.hasBoundIndexBuffer();
}

const Buffer* OpenGLContext::getBoundIndirectDrawBuffer() const {
  return bind_state_.getBoundIndirectDrawBuffer();
}

bool OpenGLContext::hasBoundIndirectDrawBuffer() const {
  return bind_state_.hasBoundIndirectDrawBuffer();
}

const Buffer* OpenGLContext::getBoundIndirectDrawVertexBuffer() const {
  return bind_state_.getBoundIndirectDrawVertexBuffer();
}

bool OpenGLContext::hasBoundIndirectDrawVertexBuffer() const {
  return bind_state_.hasBoundIndirectDrawVertexBuffer();
}

const Buffer* OpenGLContext::getBoundIndirectDrawIndexBuffer() const {
  return bind_state_.getBoundIndirectDrawIndexBuffer();
}

bool OpenGLContext::hasBoundIndirectDrawIndexBuffer() const {
  return bind_state_.hasBoundIndirectDrawIndexBuffer();
}

const Buffer* OpenGLContext::getBoundShaderStorageBuffer() const {
  return bind_state_.getBoundShaderStorageBuffer();
}

bool OpenGLContext::hasBoundShaderStorageBuffer() const {
  return bind_state_.hasBoundShaderStorageBuffer();
}

void OpenGLContext::drawVertexBuffers(const GLenum primitive_mode,
                                      const uint32_t start_index,
                                      int32_t num_items_to_draw,
                                      const GLBufferLayoutShPtr& layout) {
  auto bound_vao = getBoundVertexArray();
  auto bound_vbo = getBoundVertexBuffer();
  if (bound_vao && bound_vao->isUsable()) {
    if (num_items_to_draw < 0) {
      num_items_to_draw = bound_vao->numVertices();
    }
  } else if (bound_vbo && bound_vbo->isUsable()) {
    if (num_items_to_draw < 0) {
      num_items_to_draw =
          static_cast<const GLVertexBuffer*>(bound_vbo)->numVertices(layout);
    }
  } else {
    RUNTIME_EX_ASSERT(
        false,
        "An active and usable vertex buffer or vertex array object needs to "
        "be bound to the renderer to draw vertices");
  }

  MAPD_CHECK_GL_ERROR(glDrawArrays(primitive_mode, start_index, num_items_to_draw));
}  // namespace GL

void OpenGLContext::drawIndirectVertexBuffers(const GLenum primitive_mode,
                                              const uint32_t start_index,
                                              int32_t num_items_to_draw) {
  auto indirect_buffer =
      static_cast<const GLIndirectDrawVertexBuffer*>(getBoundIndirectDrawVertexBuffer());
  CHECK(indirect_buffer != nullptr && (hasBoundVertexBuffer() || hasBoundVertexArray()));

  if (num_items_to_draw < 0) {
    num_items_to_draw = indirect_buffer->numItems();
  }

  MAPD_CHECK_GL_ERROR(glMultiDrawArraysIndirect(
      primitive_mode,
      BUFFER_OFFSET(start_index * indirect_buffer->getStructByteSize()),
      num_items_to_draw,
      0));
}

void OpenGLContext::drawInstancedVertexBuffers(GLenum primitive_mode,
                                               const uint32_t start_instanced_index,
                                               int32_t num_items_to_draw_instanced,
                                               const uint32_t start_instances_index,
                                               int32_t num_instances) {
  auto bound_vao = getBoundVertexArray();
  auto bound_vbo = getBoundVertexBuffer();
  if (bound_vao && bound_vao->isUsable()) {
    RUNTIME_EX_ASSERT(num_items_to_draw_instanced >= 0 || num_instances >= 0,
                      "Automatically determining the number of vertices and instances to "
                      "draw is only supported when a "
                      "vertex array object is bound.");
    if (num_items_to_draw_instanced < 0) {
      num_items_to_draw_instanced = bound_vao->numVertices();
    }
    if (num_instances < 0) {
      num_instances = bound_vao->numInstances();
    }
  } else {
    RUNTIME_EX_ASSERT(
        bound_vbo && bound_vbo->isUsable(),
        "An active and usable vertex buffer or vertex array object needs to "
        "be bound to the renderer to draw vertices");
  }

  // TODO(croot): This assumes a glVertexAttribDivisor of 1
  // Should we generalize this somehow for other vertex attrib divisors?
  MAPD_CHECK_GL_ERROR(glDrawArraysInstancedBaseInstance(primitive_mode,
                                                        start_instanced_index,
                                                        num_items_to_draw_instanced,
                                                        num_instances,
                                                        start_instances_index));
}

void OpenGLContext::drawIndirectIndexBuffers(const GLenum primitive_mode,
                                             const uint32_t start_index,
                                             int32_t num_items_to_draw) {
  auto indirect_buffer =
      static_cast<const GLIndirectDrawIndexBuffer*>(getBoundIndirectDrawIndexBuffer());
  const GLIndexBuffer* ibo = nullptr;
  auto vao = getBoundVertexArray();
  if (vao) {
    ibo = vao->getLastBoundIbo();
  }
  if (!ibo) {
    ibo = static_cast<const GLIndexBuffer*>(getBoundIndexBuffer());
  }

  CHECK(indirect_buffer);
  CHECK(indirect_buffer->getResourceType() == ResourceType::kIndirectDrawIndexBuffer);
  CHECK(ibo) << "has vao: " << (vao ? "true" : "false");

  if (num_items_to_draw < 0) {
    num_items_to_draw = indirect_buffer->numItems();
  }

  MAPD_CHECK_GL_ERROR(glMultiDrawElementsIndirect(
      primitive_mode,
      static_cast<GLenum>(ibo->getIndexType()),
      BUFFER_OFFSET(start_index * indirect_buffer->getStructByteSize()),
      num_items_to_draw,
      0));
}

void OpenGLContext::drawInstancedIndexBuffers(const GLenum primitive_mode,
                                              const uint32_t start_instanced_index,
                                              int32_t num_items_to_draw_instanced,
                                              const uint32_t start_instances_index,
                                              int32_t num_instances) {
  const GLIndexBuffer* ibo = nullptr;
  auto vao = getBoundVertexArray();
  if (vao) {
    ibo = vao->getLastBoundIbo();
  }
  if (!ibo) {
    ibo = static_cast<const GLIndexBuffer*>(getBoundIndexBuffer());
  }
  CHECK(ibo != nullptr);

  if (num_items_to_draw_instanced < 0) {
    num_items_to_draw_instanced = ibo->numItems();
  }

  if (num_instances < 0) {
    RUNTIME_EX_ASSERT(vao,
                      "Automatically determining the number of instances to draw is only "
                      "supported when a vertex array "
                      "object is bound");
    num_instances = vao->numInstances();
  }

  // TODO(croot): This assumes a glVertexAttribDivisor of 1
  // Should we generalize this somehow for other vertex attrib divisors?
  MAPD_CHECK_GL_ERROR(glDrawElementsInstancedBaseInstance(
      primitive_mode,
      num_items_to_draw_instanced,
      static_cast<GLenum>(ibo->getIndexType()),
      BUFFER_OFFSET(start_instanced_index * ibo->getIndexTypeByteSize()),
      num_instances,
      start_instances_index));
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
  if (empty_vao_ == gl::GL_NONE) {
    MAPD_CHECK_GL_ERROR(glGenVertexArrays(1, &empty_vao_));
    CHECK(empty_vao_ != GL_NONE);
  }

  // clear the raw vertex and index bindings
  MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ARRAY_BUFFER, 0));
  MAPD_CHECK_GL_ERROR(glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));

  // draw the triangle with the local empty VAO bound manually
  MAPD_CHECK_GL_ERROR(glBindVertexArray(empty_vao_));
  MAPD_CHECK_GL_ERROR(glDrawArrays(GL_TRIANGLES, 0, 3));

  // original state will be restored by the ScopeGuard
}

void OpenGLContext::createResourceManager(const ShaderManager& shader_mgr) {
  gl_resource_mgr_ = std::make_unique<GLResourceManager>(*this, shader_mgr);
}

void OpenGLContext::cleanupResources() {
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

  // destroy empty VAO (with this context active)
  if (empty_vao_) {
    MAPD_CHECK_GL_ERROR(glDeleteVertexArrays(1, &empty_vao_));
  }

  gl_resource_mgr_->_cleanupResources();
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

void OpenGLContext::enableProfiling() {
#if GLRENDERER_PROFILE_MODE != GLRENDERER_PROFILE_NONE
  if (!gl_profiler_) {
    gl_profiler_ = std::make_shared<GfxDriver::GL::GLProfiler>("OpenGLContext::");
  }
#endif
}

GLProfilerShPtr OpenGLContext::getProfiler() {
  return gl_profiler_;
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

void OpenGLContext::bindMaterial(const MaterialUqPtr& material) {
  // @TODO(se) will Material ever be null here?
  if (material) {
    bind_state_.bindShader(material->getMaterialShader());
    material->prepareForRendering();
  } else {
    bind_state_.bindShader(nullptr);
  }
}

}  // namespace GL
}  // namespace GfxDriver
