#include "GfxDriver/Drivers/GL/State/GLBindState.h"

#include <glbinding/gl/functions.h>

#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/Resources/GLPixelBuffer2d.h"
#include "GfxDriver/Drivers/GL/Resources/GLShaderProgram.h"
#include "GfxDriver/Drivers/GL/Resources/GLVertexArray.h"
#include "GfxDriver/Resources/Buffer.h"
#include "GfxDriver/Resources/Framebuffer.h"
#include "GfxDriver/Resources/IndirectDrawBuffer.h"
#include "GfxDriver/Resources/ShaderStorageBuffer.h"
#include "GfxDriver/Resources/UniformBuffer.h"

using namespace gl;

namespace gfx {
namespace GL {

#ifndef NDEBUG
#define CHECK_IN_SYNC_GL_STATE_INDEXED(enumval, rsrcid, index)                      \
  ([&]() {                                                                          \
    GLint currid;                                                                   \
    if (index < 0) {                                                                \
      CHECK_GL_ERROR(glGetIntegerv(enumval, &currid));                              \
    } else {                                                                        \
      CHECK_GL_ERROR(glGetIntegeri_v(enumval, (GLuint)index, &currid));             \
    }                                                                               \
    RUNTIME_EX_ASSERT(currid == static_cast<GLint>(rsrcid),                         \
                      "Invalid internal GL state for enum: " +                      \
                          std::to_string(static_cast<int>(enumval)) +               \
                          ". The current rsrc id is " + std::to_string(currid) +    \
                          " but was expecting it to be " + std::to_string(rsrcid) + \
                          ".");                                                     \
  }())
#define CHECK_IN_SYNC_GL_STATE(enumval, rsrcid) \
  CHECK_IN_SYNC_GL_STATE_INDEXED(enumval, rsrcid, -1)
#else
#define CHECK_IN_SYNC_GL_STATE_INDEXED(enumval, rsrcid, index)
#define CHECK_IN_SYNC_GL_STATE(enumval, rsrcid)
#endif

GLBindState::GLBindState()
    : bound_fbo_(nullptr)
    , bound_shader_program_(nullptr)
    , bound_vao_(nullptr)
    , bound_write_pbo_(nullptr)
    , bound_indirect_vertex_buffer_(nullptr)
    , bound_indirect_index_buffer_(nullptr) {}

void GLBindState::bindFramebuffer(const Framebuffer* fbo) {
  GLuint fbo_id = (fbo ? fbo->getResourceHandle() : 0);

  if (bound_fbo_ != fbo) {
    CHECK_GL_ERROR(glBindFramebuffer(GL_FRAMEBUFFER, fbo_id));
    bound_fbo_ = fbo;
  }

  CHECK_IN_SYNC_GL_STATE(GL_FRAMEBUFFER_BINDING, fbo_id);
}

void GLBindState::bindShaderProgram(const GLShaderProgram* shader_program) {
  GLuint program_id = (shader_program ? shader_program->getResourceHandle() : 0);

  if (bound_shader_program_ != shader_program) {
    CHECK_GL_ERROR(glUseProgram(program_id));
    bound_shader_program_ = shader_program;
  }

  CHECK_IN_SYNC_GL_STATE(GL_CURRENT_PROGRAM, program_id);
}

void GLBindState::bindVertexArray(const GLVertexArray* vao) {
  GLuint vao_id = (vao ? vao->getResourceHandle() : 0);

  if (bound_vao_ != vao) {
    CHECK_GL_ERROR(glBindVertexArray(vao_id));
    bound_vao_ = vao;
  }

  CHECK_IN_SYNC_GL_STATE(GL_VERTEX_ARRAY_BINDING, vao_id);
}

void GLBindState::bindWritePixelBuffer(const GLPixelBuffer2d* pbo) {
  GLuint pbo_id = (pbo ? pbo->getResourceHandle() : 0);

  if (bound_write_pbo_ != pbo) {
    CHECK_GL_ERROR(glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo_id));
    bound_write_pbo_ = pbo;
  }

  CHECK_IN_SYNC_GL_STATE(GL_PIXEL_PACK_BUFFER_BINDING, pbo_id);
}

void GLBindState::bindIndirectDrawVertexBuffer(
    const IndirectDrawVertexBuffer* indirect_buffer) {
  GLuint indirect_buffer_id =
      (indirect_buffer ? indirect_buffer->getResourceHandle() : 0);

  if (bound_indirect_vertex_buffer_ != indirect_buffer) {
    CHECK_GL_ERROR(glBindBuffer(GL_DRAW_INDIRECT_BUFFER, indirect_buffer_id));
    bound_indirect_vertex_buffer_ = indirect_buffer;
  }
  bound_indirect_index_buffer_ = nullptr;

  CHECK_IN_SYNC_GL_STATE(GL_DRAW_INDIRECT_BUFFER_BINDING, indirect_buffer_id);
}

void GLBindState::bindIndirectDrawIndexBuffer(
    const IndirectDrawIndexBuffer* indirect_buffer) {
  GLuint indirect_buffer_id =
      (indirect_buffer ? indirect_buffer->getResourceHandle() : 0);

  if (bound_indirect_index_buffer_ != indirect_buffer) {
    CHECK_GL_ERROR(glBindBuffer(GL_DRAW_INDIRECT_BUFFER, indirect_buffer_id));
    bound_indirect_index_buffer_ = indirect_buffer;
  }
  bound_indirect_vertex_buffer_ = nullptr;

  CHECK_IN_SYNC_GL_STATE(GL_DRAW_INDIRECT_BUFFER_BINDING, indirect_buffer_id);
}

void GLBindState::bindUniformBuffer(const uint32_t binding, const UniformBuffer* ubo) {
  auto itr = bound_ubos_.find(binding);
  if (ubo) {
    CHECK(itr == bound_ubos_.end()) << "Failed to unbind previous UBO";
  }

  GLuint ubo_id = (ubo ? ubo->getResourceHandle() : 0);
  CHECK_GL_ERROR(glBindBufferBase(GL_UNIFORM_BUFFER, binding, ubo_id));

  if (ubo) {
    CHECK(bound_ubos_.try_emplace(binding, ubo).second);
  } else if (itr != bound_ubos_.end()) {
    bound_ubos_.erase(itr);
  }

  CHECK_IN_SYNC_GL_STATE_INDEXED(GL_UNIFORM_BUFFER_BINDING, ubo_id, binding);
}

void GLBindState::bindShaderStorageBuffer(const uint32_t binding,
                                          const ShaderStorageBuffer* ssbo) {
  auto itr = bound_ssbos_.find(binding);
  if (ssbo) {
    CHECK(itr == bound_ssbos_.end()) << "Failed to unbind previous SSBO";
  }

  GLuint ssbo_id = (ssbo ? ssbo->getResourceHandle() : 0);
  CHECK_GL_ERROR(glBindBufferBase(GL_SHADER_STORAGE_BUFFER, binding, ssbo_id));

  if (ssbo) {
    CHECK(bound_ssbos_.try_emplace(binding, ssbo).second);
  } else if (itr != bound_ssbos_.end()) {
    bound_ssbos_.erase(itr);
  }

  CHECK_IN_SYNC_GL_STATE_INDEXED(GL_SHADER_STORAGE_BUFFER_BINDING, ssbo_id, binding);
}

const Framebuffer* GLBindState::getBoundFramebuffer() const {
  return bound_fbo_;
}

const GLShaderProgram* GLBindState::getBoundShaderProgram() const {
  return bound_shader_program_;
}

const GLVertexArray* GLBindState::getBoundVertexArray() const {
  return bound_vao_;
}

const GLPixelBuffer2d* GLBindState::getBoundWritePixelBuffer() const {
  return bound_write_pbo_;
}

const IndirectDrawVertexBuffer* GLBindState::getBoundIndirectDrawVertexBuffer() const {
  return bound_indirect_vertex_buffer_;
}

const IndirectDrawIndexBuffer* GLBindState::getBoundIndirectDrawIndexBuffer() const {
  return bound_indirect_index_buffer_;
}

}  // namespace GL
}  // namespace gfx
