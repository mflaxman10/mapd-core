#include "GfxDriver/Drivers/GL/OpenGLContext.h"

#include <array>
#include <thread>

#include <glbinding/Binding.h>
#include <glbinding/gl/gl.h>

#include "GfxDriver/Colors/ColorRGBA.h"
#include "GfxDriver/DriverInstance.h"
#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/Commands/GLCommandExecutor.h"
#include "GfxDriver/Drivers/GL/GLProfiler.h"
#include "GfxDriver/Drivers/GL/GLResourceManager.h"
#include "GfxDriver/Drivers/GL/Pipeline/GLComputePipeline.h"
#include "GfxDriver/Drivers/GL/Pipeline/GLMaterial.h"
#include "GfxDriver/Drivers/GL/Pipeline/GLPipeline.h"
#include "GfxDriver/Drivers/GL/Resources/GLFramebuffer.h"
#include "GfxDriver/Drivers/GL/Resources/GLVertexArray.h"
#include "GfxDriver/RenderError.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/Buffer.h"
#include "GfxDriver/Resources/IndirectDrawBuffer.h"
#include "GfxDriver/Resources/VertexBuffer.h"
#include "Shared/scope.h"

using namespace gl;

namespace gfx {
namespace GL {

OpenGLContext* OpenGLContext::getGLFromDevice(const DeviceContext& device_context) {
  return const_cast<OpenGLContext*>(dynamic_cast<const OpenGLContext*>(&device_context));
}

OpenGLContext::OpenGLContext(const BaseDriver& driver)
    : DeviceContext(driver)
    , capability_bits_{0u}
    , bind_state_{}
    , current_material_{nullptr} {}

OpenGLContext::~OpenGLContext() {
  destructBase();
}

void OpenGLContext::init() {
  DeviceContext::ContextGuard ctx_guard(this, true);

  // Set clipping to be consistent with Vulkan / Direct X
  CHECK_GL_ERROR(glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE));

  // Initialize clear values
  CHECK_GL_ERROR(glClearColor(0.0f, 0.0f, 0.0f, 0.0f));
  CHECK_GL_ERROR(glClearDepthf(0.0f));
  CHECK_GL_ERROR(glClearStencil(0));
}

ResourceManager& OpenGLContext::getResourceManager() const {
  RUNTIME_EX_ASSERT(
      gl_resource_mgr_ != nullptr,
      "OpenGLContext has not been properly created. Cannot get resource manager.");
  return *gl_resource_mgr_;
}

DeviceCapabilityBits OpenGLContext::getCapabilityBits() const {
  return capability_bits_;
}

void OpenGLContext::clearAttachmentsToZero(RenderPass::ClearBits clear_bits) const {
  if (any_bits_set(clear_bits)) {
    ClearBufferMask mask = static_cast<ClearBufferMask>(0u);
    if (any_bits_set(clear_bits & RenderPass::ClearBits::kColor)) {
      mask |= GL_COLOR_BUFFER_BIT;
    }
    if (any_bits_set(clear_bits & RenderPass::ClearBits::kDepth)) {
      mask |= GL_DEPTH_BUFFER_BIT;
    }
    if (any_bits_set(clear_bits & RenderPass::ClearBits::kStencil)) {
      mask |= GL_STENCIL_BUFFER_BIT;
    }
    CHECK_GL_ERROR(glClear(mask));
  }
}

void OpenGLContext::bindPipeline(const Pipeline& pipeline) {
  if (pipeline.getType() == Pipeline::kCompute) {
    static_cast<const GLComputePipeline*>(&pipeline)->bind();
  } else {
    static_cast<const GLPipeline*>(&pipeline)->bind();
  }
}

void OpenGLContext::comparePipeline(const Pipeline& pipeline) {
  static_cast<const GLPipeline*>(&pipeline)->compare();
}

void OpenGLContext::unbindPipeline() {
  GLPipeline::unbind(*this);
}

void OpenGLContext::setViewport(const uint32_t x,
                                const uint32_t y,
                                const uint32_t width,
                                const uint32_t height) {
  // TODO(croot): support indexed viewports?
  RENDER_LOG_SCOPE_P(getGpuId())
      << " viewport " << '[' << x << ", " << y << ", " << width << ", " << height << ']';
  CHECK_GL_ERROR(glViewport(x, y, width, height));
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
                                            const LayoutBuffer* ssbo) {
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

  CHECK_GL_ERROR(glDrawArrays(primitive_mode, start_index, num_items_to_draw));
}

void OpenGLContext::drawIndirectVertexBuffers(const GLenum primitive_mode,
                                              const uint32_t start_index,
                                              int32_t num_items_to_draw) {
  RENDER_LOG_SCOPE();
  auto bound_vao = bind_state_.getBoundVertexArray();
  CHECK(bound_vao && bound_vao->isUsable());

  auto indirect_buffer = bind_state_.getBoundIndirectDrawVertexBuffer();
  CHECK(indirect_buffer);

  if (num_items_to_draw < 0) {
    num_items_to_draw = indirect_buffer->numItems();
  }

  CHECK_GL_ERROR(glMultiDrawArraysIndirect(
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
  RENDER_LOG_SCOPE();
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
  CHECK_GL_ERROR(glDrawArraysInstancedBaseInstance(primitive_mode,
                                                   start_instanced_index,
                                                   num_items_to_draw_instanced,
                                                   num_instances,
                                                   start_instances_index));
}

namespace {

gl::GLenum index_data_type_to_enum(const IndexBufferDataType index_data_type) {
  switch (index_data_type) {
    case IndexBufferDataType::kUnsigned32:
      return gl::GL_UNSIGNED_INT;
    case IndexBufferDataType::kUnsigned16:
      return gl::GL_UNSIGNED_SHORT;
  }
  return gl::GL_NONE;
}

}  // namespace

void OpenGLContext::drawIndirectIndexBuffers(const GLenum primitive_mode,
                                             const uint32_t start_index,
                                             int32_t num_items_to_draw) {
  RENDER_LOG_SCOPE();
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

  CHECK_GL_ERROR(glMultiDrawElementsIndirect(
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
  RENDER_LOG_SCOPE();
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
  CHECK_GL_ERROR(glDrawElementsInstancedBaseInstance(
      primitive_mode,
      num_items_to_draw_instanced,
      index_data_type_to_enum(ibo->getIndexDataType()),
      BUFFER_OFFSET(start_instanced_index * ibo->getIndexDataTypeByteSize()),
      num_instances,
      start_instances_index));
}

void OpenGLContext::drawMeshTasksNV(const uint32_t task_count,
                                    const uint32_t first_task) {}

void OpenGLContext::drawFullscreenQuad() {
  RENDER_LOG_SCOPE();
  // fetch the raw current bindings
  GLint vbo_id = 0;
  GLint ibo_id = 0;
  GLint vao_id = 0;
  CHECK_GL_ERROR(glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &vbo_id));
  CHECK_GL_ERROR(glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &ibo_id));
  CHECK_GL_ERROR(glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao_id));

  // restore at all costs
  ScopeGuard restore_bindings = [&]() {
    // restore the raw previous bindings (if any)
    CHECK_GL_ERROR(glBindBuffer(GL_ARRAY_BUFFER, vbo_id));
    CHECK_GL_ERROR(glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo_id));
    CHECK_GL_ERROR(glBindVertexArray(vao_id));
  };

  // lazy-create the local empty VAO to use
  if (empty_vao_ == gl::GL_NONE) {
    CHECK_GL_ERROR(glGenVertexArrays(1, &empty_vao_));
    CHECK(empty_vao_ != GL_NONE);
  }

  // clear the raw vertex and index bindings
  CHECK_GL_ERROR(glBindBuffer(GL_ARRAY_BUFFER, 0));
  CHECK_GL_ERROR(glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));

  // draw the triangle with the local empty VAO bound manually
  CHECK_GL_ERROR(glBindVertexArray(empty_vao_));
  CHECK_GL_ERROR(glDrawArrays(GL_TRIANGLES, 0, 3));

  // original state will be restored by the ScopeGuard
}

void OpenGLContext::fillBuffer(const Buffer& buffer,
                               uint32_t data,
                               uint64_t num_bytes,
                               uint64_t offset) {
  CHECK_GL_ERROR(glClearNamedBufferSubData(buffer.getResourceHandle(),
                                           GL_R32UI,
                                           offset,
                                           num_bytes,
                                           GL_RED_INTEGER,
                                           GL_UNSIGNED_INT,
                                           &data));
}

void OpenGLContext::copyBuffer(const Buffer& src_buffer,
                               const Buffer& dst_buffer,
                               uint64_t num_bytes,
                               uint64_t src_offset,
                               uint64_t dst_offset) {
  CHECK_GL_ERROR(glCopyNamedBufferSubData(src_buffer.getResourceHandle(),
                                          dst_buffer.getResourceHandle(),
                                          src_offset,
                                          dst_offset,
                                          num_bytes));
}

void OpenGLContext::createResourceManager(const ShaderManager& shader_mgr) {
  gl_resource_mgr_ = std::make_unique<GLResourceManager>(*this, shader_mgr);
}

void OpenGLContext::createCommandList() {
  command_executor_ = std::make_unique<GLCommandExecutor>(*this);
  command_list_ = std::make_unique<CommandList>(*command_executor_);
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
    CHECK_GL_ERROR(glDeleteVertexArrays(1, &empty_vao_));
  }

  gl_resource_mgr_->cleanupResources();
  ::glbinding::Binding::releaseCurrentContext();

  // TODO(scb) at this point we are in limbo state. We should just delete
  // the entire context and recreate it if needed.
}

void OpenGLContext::memoryBarrier(ImageMemoryBarrierType barrier_type) {
  switch (barrier_type) {
    case ImageMemoryBarrierType::kImageLayout:
      break;  // not relevant to GL
    case ImageMemoryBarrierType::kStorageImageWriteRead:
      glMemoryBarrierByRegion(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
      break;
    default:
      UNREACHABLE();
  }
}

void OpenGLContext::dispatchCompute(const uint32_t group_count_x,
                                    const uint32_t group_count_y,
                                    const uint32_t group_count_z) {
  CHECK_GL_ERROR(glDispatchCompute(group_count_x, group_count_y, group_count_z));
}

void OpenGLContext::flush() {
  CHECK_GL_ERROR(glFlush());
}

void OpenGLContext::finish() {
  CHECK_GL_ERROR(glFinish());
}

void OpenGLContext::enableProfiling() {
#if GLRENDERER_PROFILE_MODE != GLRENDERER_PROFILE_NONE
  if (!gl_profiler_) {
    gl_profiler_ = std::make_shared<gfx::GL::GLProfiler>("OpenGLContext::");
  }
#endif
}

GLProfilerShPtr OpenGLContext::getProfiler() {
  return gl_profiler_;
}

void OpenGLContext::bindMaterial(const Material* material) {
  if (current_material_) {
    auto* gl_material = static_cast<const GLMaterial*>(current_material_);
    gl_material->unbindResources();
    bind_state_.bindShaderProgram(nullptr);
    current_material_ = nullptr;
  }
  if (material) {
    auto* gl_material = static_cast<const GLMaterial*>(material);
    bind_state_.bindShaderProgram(gl_material->getMaterialShaderProgram());
    gl_material->bindResources();
    current_material_ = material;
  }
}

}  // namespace GL
}  // namespace gfx
