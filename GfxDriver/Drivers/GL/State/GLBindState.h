#pragma once

#include <unordered_map>

#include "GfxDriver/Drivers/GL/Resources/Enums.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Drivers/GL/Types.h"

namespace GfxDriver {
namespace GL {

class GLBindState {
 public:
  const Framebuffer* bound_fbo_;
  const Shader* bound_shader_;
  const GLVertexArray* bound_vao_;
  const Buffer* bound_write_pbo_;
  const Buffer* bound_indirect_buffer_;
  std::unordered_map<uint32_t, const Buffer*> bound_ubos_;
  std::unordered_map<uint32_t, const Buffer*> bound_ssbos_;

  ~GLBindState() = default;

  void bindFramebuffer(const Framebuffer* fbo);
  void bindShader(const Shader* shader);
  void bindVertexArray(const GLVertexArray* vao);
  void bindWritePixelBuffer(const Buffer* pbo);
  void bindIndirectDrawBuffer(const Buffer* indirect_buffer);
  void bindUniformBuffer(const uint32_t binding, const Buffer* ubo);
  void bindShaderStorageBuffer(const uint32_t binding, const Buffer* ssbo);

  const Framebuffer* getBoundFramebuffer() const;
  const Shader* getBoundShader() const;
  const GLVertexArray* getBoundVertexArray() const;
  const Buffer* getBoundWritePixelBuffer() const;
  const Buffer* getBoundIndirectDrawVertexBuffer() const;
  const Buffer* getBoundIndirectDrawIndexBuffer() const;

 private:
  GLBindState();

  friend class ::GfxDriver::GL::OpenGLContext;
};

}  // namespace GL
}  // namespace GfxDriver
