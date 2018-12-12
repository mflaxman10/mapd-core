#ifndef GFXDRIVER_GL_STATE_GLBINDSTATE_H_
#define GFXDRIVER_GL_STATE_GLBINDSTATE_H_

#include "../Resources/Enums.h"
#include "../Resources/Types.h"
#include "../Types.h"

namespace GfxDriver {
namespace GL {

// TODO (scb): Once all Resource destruction is explicitly managed through
// ResourceManager, these need to be converted to raw pointers, with the Destroy* methods
// in ResourceManager being responsible for unbinding and NULLing bound objects before
// destroying them.

class GLBindState {
 public:
  GLTexture2dWkPtr boundTex2d;
  GLTexture2dArrayWkPtr boundTex2dArray;
  GLVertexBufferWkPtr boundVbo;
  GLFramebufferWkPtr boundReadFbo;
  GLFramebufferWkPtr boundDrawFbo;
  GLShaderWkPtr boundShader;
  GLVertexArrayWkPtr boundVao;
  GLPixelBuffer2dWkPtr boundReadPbo;
  GLPixelBuffer2dWkPtr boundWritePbo;
  GLUniformBufferWkPtr boundUbo;
  GLIndexBufferWkPtr boundIbo;
  GLIndirectDrawBufferWkPtr boundIndirectBuffer;
  GLShaderStorageBufferWkPtr boundSsbo;

  ~GLBindState() = default;

  void bindResource(const GLResourceShPtr& rsrc);
  void unbindAllTextureResources();
  void bindTexture2d(const GLTexture2dShPtr& texRsrc);
  void bindTexture2dArray(const GLTexture2dArrayShPtr& texArrayRsrc);
  void bindVertexBuffer(const GLVertexBufferShPtr& vboRsrc);
  void bindFramebuffer(const GLFramebufferShPtr& fbRsrc, const FboBind bindType);
  void bindShader(const GLShaderShPtr& shaderRsrc);
  void bindVertexArray(const GLVertexArrayShPtr& vaoRsrc);
  void bindReadPixelBuffer(const GLPixelBuffer2dShPtr& pboRsrc);
  void bindWritePixelBuffer(const GLPixelBuffer2dShPtr& pboRsrc);
  void bindUniformBuffer(const GLUniformBufferShPtr& uboRsrc);
  void bindIndexBuffer(const GLIndexBufferShPtr& iboRsrc);
  void bindIndirectDrawBuffer(const GLIndirectDrawBufferShPtr& indirectRsrc);
  void bindShaderStorageBuffer(const GLShaderStorageBufferShPtr& ssboRsrc);

  GLTexture2dShPtr getBoundTexture2d() const;
  bool hasBoundTexture2d() const;

  GLTexture2dArrayShPtr getBoundTexture2dArray() const;
  bool hasBoundTexture2dArray() const;

  GLVertexBufferShPtr getBoundVertexBuffer() const;
  bool hasBoundVertexBuffer() const;

  GLFramebufferShPtr getBoundFramebuffer(const FboBind bindType) const;
  bool hasBoundFramebuffer(const FboBind bindType) const;

  GLShaderShPtr getBoundShader() const;
  bool hasBoundShader() const;

  GLVertexArrayShPtr getBoundVertexArray() const;
  bool hasBoundVertexArray() const;

  GLPixelBuffer2dShPtr getBoundReadPixelBuffer() const;
  bool hasBoundReadPixelBuffer() const;

  GLPixelBuffer2dShPtr getBoundWritePixelBuffer() const;
  bool hasBoundWritePixelBuffer() const;

  GLUniformBufferShPtr getBoundUniformBuffer() const;
  bool hasBoundUniformBuffer() const;

  GLIndexBufferShPtr getBoundIndexBuffer() const;
  bool hasBoundIndexBuffer() const;

  GLIndirectDrawBufferShPtr getBoundIndirectDrawBuffer() const;
  bool hasBoundIndirectDrawBuffer() const;

  GLIndirectDrawVertexBufferShPtr getBoundIndirectDrawVertexBuffer() const;
  bool hasBoundIndirectDrawVertexBuffer() const;

  GLIndirectDrawIndexBufferShPtr getBoundIndirectDrawIndexBuffer() const;
  bool hasBoundIndirectDrawIndexBuffer() const;

  GLShaderStorageBufferShPtr getBoundShaderStorageBuffer() const;
  bool hasBoundShaderStorageBuffer() const;

 private:
  GLBindState() = default;

  friend class ::GfxDriver::GL::OpenGLContext;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_STATE_GLBINDSTATE_H_
