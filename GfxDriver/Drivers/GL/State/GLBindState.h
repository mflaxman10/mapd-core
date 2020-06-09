#pragma once

#include <unordered_map>

#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Resources/Types.h"

namespace gfx {
namespace GL {

class OpenGLContext;

class GLBindState {
 public:
  const Framebuffer* bound_fbo_;
  const GLShaderProgram* bound_shader_program_;
  const GLVertexArray* bound_vao_;
  const GLPixelBuffer2d* bound_write_pbo_;
  const IndirectDrawVertexBuffer* bound_indirect_vertex_buffer_;
  const IndirectDrawIndexBuffer* bound_indirect_index_buffer_;
  std::unordered_map<uint32_t, const UniformBuffer*> bound_ubos_;
  std::unordered_map<uint32_t, const ShaderStorageBuffer*> bound_ssbos_;

  ~GLBindState() = default;

  void bindFramebuffer(const Framebuffer* fbo);
  void bindShaderProgram(const GLShaderProgram* shader_program);
  void bindVertexArray(const GLVertexArray* vao);
  void bindWritePixelBuffer(const GLPixelBuffer2d* pbo);
  void bindIndirectDrawVertexBuffer(const IndirectDrawVertexBuffer* indirect_buffer);
  void bindIndirectDrawIndexBuffer(const IndirectDrawIndexBuffer* indirect_buffer);
  void bindUniformBuffer(const uint32_t binding, const UniformBuffer* ubo);
  void bindShaderStorageBuffer(const uint32_t binding, const ShaderStorageBuffer* ssbo);

  const Framebuffer* getBoundFramebuffer() const;
  const GLShaderProgram* getBoundShaderProgram() const;
  const GLVertexArray* getBoundVertexArray() const;
  const GLPixelBuffer2d* getBoundWritePixelBuffer() const;
  const IndirectDrawVertexBuffer* getBoundIndirectDrawVertexBuffer() const;
  const IndirectDrawIndexBuffer* getBoundIndirectDrawIndexBuffer() const;

 private:
  GLBindState();

  friend class ::gfx::GL::OpenGLContext;
};

}  // namespace GL
}  // namespace gfx
