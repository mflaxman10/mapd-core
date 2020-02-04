#include "GfxDriver/Drivers/GL/OpenGLContext.h"

#include <array>
#include <thread>

#include <glbinding/Binding.h>
#include <glbinding/gl/gl.h>

#include "GfxDriver/Colors/ColorRGBA.h"
#include "GfxDriver/DriverInstance.h"
#include "GfxDriver/Drivers/GL/GLProfiler.h"
#include "GfxDriver/Drivers/GL/GLResourceManager.h"
#include "GfxDriver/Drivers/GL/MapDGL.h"
#include "GfxDriver/Drivers/GL/Pipeline/GLMaterial.h"
#include "GfxDriver/Drivers/GL/Resources/GLFramebuffer.h"
#include "GfxDriver/Drivers/GL/Resources/GLVertexArray.h"
#include "GfxDriver/RenderError.h"
#include "GfxDriver/Resources/Buffer.h"
#include "GfxDriver/Resources/IndirectDrawBuffer.h"
#include "GfxDriver/Resources/VertexBuffer.h"
#include "Shared/scope.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

OpenGLContext* OpenGLContext::getGLFromDevice(const DeviceContext& device_context) {
  return const_cast<OpenGLContext*>(dynamic_cast<const OpenGLContext*>(&device_context));
}

OpenGLContext::OpenGLContext(const BaseDriver& driver)
    : DeviceContext(driver), bind_state_(), current_material_(nullptr) {}

OpenGLContext::~OpenGLContext() {}

ResourceManager& OpenGLContext::getResourceManager() const {
  RUNTIME_EX_ASSERT(
      gl_resource_mgr_ != nullptr,
      "OpenGLContext has not been properly created. Cannot get resource manager.");
  return *gl_resource_mgr_;
}

void OpenGLContext::clearColorAttachment(float r, float g, float b, float a) const {
  MAPD_CHECK_GL_ERROR(glClearColor(r, g, b, a));
  MAPD_CHECK_GL_ERROR(glClear(GL_COLOR_BUFFER_BIT));
}

void OpenGLContext::clearDepthAttachment(float depth) const {
  MAPD_CHECK_GL_ERROR(glClearDepthf(depth));
  MAPD_CHECK_GL_ERROR(glClear(GL_DEPTH_BUFFER_BIT));
}

void OpenGLContext::clearStencilAttachment(const int32_t stencil) const {
  MAPD_CHECK_GL_ERROR(glClearBufferiv(GL_STENCIL, 0, &stencil));
}

void OpenGLContext::clearAttachmentsToZero() const {
  MAPD_CHECK_GL_ERROR(glClearColor(0.0f, 0.0f, 0.0f, 0.0f));
  MAPD_CHECK_GL_ERROR(glClearDepthf(0.0f));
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

void OpenGLContext::bindFramebuffer(const Framebuffer* fbo) {
  bind_state_.bindFramebuffer(fbo);
}

void OpenGLContext::bindVertexArray(const GLVertexArray* vao) {
  bind_state_.bindVertexArray(vao);
}

void OpenGLContext::bindWritePixelBuffer(const GLPixelBuffer2d* pbo) {
  bind_state_.bindWritePixelBuffer(pbo);
}

void OpenGLContext::bindIndirectDrawVertexBuffer(
    const IndirectDrawVertexBuffer* indirect) {
  bind_state_.bindIndirectDrawVertexBuffer(indirect);
}

void OpenGLContext::bindIndirectDrawIndexBuffer(const IndirectDrawIndexBuffer* indirect) {
  bind_state_.bindIndirectDrawIndexBuffer(indirect);
}

void OpenGLContext::bindUniformBuffer(const uint32_t binding, const UniformBuffer* ubo) {
  bind_state_.bindUniformBuffer(binding, ubo);
}

void OpenGLContext::bindShaderStorageBuffer(const uint32_t binding,
                                            const ShaderStorageBuffer* ssbo) {
  bind_state_.bindShaderStorageBuffer(binding, ssbo);
}

const Framebuffer* OpenGLContext::getBoundFramebuffer() const {
  return bind_state_.getBoundFramebuffer();
}

const GLVertexArray* OpenGLContext::getBoundVertexArray() const {
  return bind_state_.getBoundVertexArray();
}

const GLPixelBuffer2d* OpenGLContext::getBoundWritePixelBuffer() const {
  return bind_state_.getBoundWritePixelBuffer();
}

const IndirectDrawVertexBuffer* OpenGLContext::getBoundIndirectDrawVertexBuffer() const {
  return bind_state_.getBoundIndirectDrawVertexBuffer();
}

const IndirectDrawIndexBuffer* OpenGLContext::getBoundIndirectDrawIndexBuffer() const {
  return bind_state_.getBoundIndirectDrawIndexBuffer();
}

void OpenGLContext::drawVertexBuffers(const GLenum primitive_mode,
                                      const uint32_t start_index,
                                      int32_t num_items_to_draw,
                                      const BufferLayoutShPtr& layout) {
  auto bound_vao = bind_state_.getBoundVertexArray();
  CHECK(bound_vao && bound_vao->isUsable());

  if (num_items_to_draw < 0) {
    num_items_to_draw = bound_vao->numVertices();
  }

  MAPD_CHECK_GL_ERROR(glDrawArrays(primitive_mode, start_index, num_items_to_draw));
}

void OpenGLContext::drawIndirectVertexBuffers(const GLenum primitive_mode,
                                              const uint32_t start_index,
                                              int32_t num_items_to_draw) {
  auto bound_vao = bind_state_.getBoundVertexArray();
  CHECK(bound_vao && bound_vao->isUsable());

  auto indirect_buffer = bind_state_.getBoundIndirectDrawVertexBuffer();
  CHECK(indirect_buffer);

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
  auto bound_vao = bind_state_.getBoundVertexArray();
  CHECK(bound_vao && bound_vao->isUsable());

  if (num_items_to_draw_instanced < 0) {
    num_items_to_draw_instanced = bound_vao->numVertices();
  }

  if (num_instances < 0) {
    num_instances = bound_vao->numInstances();
  }

  // TODO(croot): This assumes a glVertexAttribDivisor of 1
  // Should we generalize this somehow for other vertex attrib divisors?
  MAPD_CHECK_GL_ERROR(glDrawArraysInstancedBaseInstance(primitive_mode,
                                                        start_instanced_index,
                                                        num_items_to_draw_instanced,
                                                        num_instances,
                                                        start_instances_index));
}

namespace {

gl::GLenum index_data_type_to_enum(const IndexBufferDataType index_data_type) {
  switch (index_data_type) {
    case IndexBufferDataType::kUnsignedInt:
      return gl::GL_UNSIGNED_INT;
    case IndexBufferDataType::kUnsignedShort:
      return gl::GL_UNSIGNED_SHORT;
  }
  return gl::GL_NONE;
}

}  // namespace

void OpenGLContext::drawIndirectIndexBuffers(const GLenum primitive_mode,
                                             const uint32_t start_index,
                                             int32_t num_items_to_draw) {
  auto bound_vao = bind_state_.getBoundVertexArray();
  CHECK(bound_vao && bound_vao->isUsable());

  auto ibo = bound_vao->getLastBoundIbo();
  CHECK(ibo);

  auto indirect_buffer = bind_state_.getBoundIndirectDrawIndexBuffer();
  CHECK(indirect_buffer);
  CHECK(indirect_buffer->getResourceType() == ResourceType::kIndirectDrawIndexBuffer);

  if (num_items_to_draw < 0) {
    num_items_to_draw = indirect_buffer->numItems();
  }

  MAPD_CHECK_GL_ERROR(glMultiDrawElementsIndirect(
      primitive_mode,
      index_data_type_to_enum(ibo->getIndexDataType()),
      BUFFER_OFFSET(start_index * indirect_buffer->getStructByteSize()),
      num_items_to_draw,
      0));
}

void OpenGLContext::drawInstancedIndexBuffers(const GLenum primitive_mode,
                                              const uint32_t start_instanced_index,
                                              int32_t num_items_to_draw_instanced,
                                              const uint32_t start_instances_index,
                                              int32_t num_instances) {
  auto bound_vao = bind_state_.getBoundVertexArray();
  CHECK(bound_vao && bound_vao->isUsable());

  auto ibo = bound_vao->getLastBoundIbo();
  CHECK(ibo);

  if (num_items_to_draw_instanced < 0) {
    num_items_to_draw_instanced = ibo->numItems();
  }

  if (num_instances < 0) {
    num_instances = bound_vao->numInstances();
  }

  // TODO(croot): This assumes a glVertexAttribDivisor of 1
  // Should we generalize this somehow for other vertex attrib divisors?
  MAPD_CHECK_GL_ERROR(glDrawElementsInstancedBaseInstance(
      primitive_mode,
      num_items_to_draw_instanced,
      index_data_type_to_enum(ibo->getIndexDataType()),
      BUFFER_OFFSET(start_instanced_index * ibo->getIndexDataTypeByteSize()),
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

void OpenGLContext::bindMaterial(Material* material) {
  // @TODO(se) improve this?
  // really don't want a member variable outside BindState (?)
  // the intention is to enforce explicit unbind before binding new
  // so that we can unbind other stuff from the previous material
  // most obviously the associated UBOs
  if (material) {
    // for now, enforce unbind before new bind
    CHECK(current_material_ == nullptr)
        << "Context still has bound material for '"
        << current_material_->getMaterialShader()->getTrackingData().origin
        << "' when binding material for '"
        << material->getMaterialShader()->getTrackingData().origin << "'";
    CHECK(bind_state_.getBoundShader() == nullptr)
        << "BindState still has bound program for '"
        << bind_state_.getBoundShader()->getTrackingData().origin
        << "' when binding material for '"
        << material->getMaterialShader()->getTrackingData().origin;
    bind_state_.bindShader(material->getMaterialShader());
    material->prepareForRendering();
    current_material_ = material;
  } else if (current_material_) {
    // tolerate repeated unbinds
    CHECK(current_material_->getMaterialShader() == bind_state_.getBoundShader())
        << "No current program";
    current_material_->unprepareForRendering();
    bind_state_.bindShader(nullptr);
    current_material_ = nullptr;
  }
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
