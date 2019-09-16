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
  const Texture2d* boundTex2d;
  const Texture2dArray* boundTex2dArray;
  const Buffer* boundVbo;
  const Framebuffer* boundFbo;
  const Shader* boundShader;
  const GLVertexArray* boundVao;
  const Buffer* boundReadPbo;
  const Buffer* boundWritePbo;
  const Buffer* boundUbo;
  const Buffer* boundIbo;
  const Buffer* boundIndirectBuffer;
  const Buffer* boundSsbo;

  ~GLBindState() = default;

  void unbindAllTextureResources();
  void bindTexture2d(const Texture2d* texRsrc);
  void bindTexture2dArray(const Texture2dArray* texArrayRsrc);
  void bindVertexBuffer(const Buffer* vboRsrc);
  void bindFramebuffer(const Framebuffer* fbRsrc);
  void bindShader(const Shader* shaderRsrc);
  void bindVertexArray(const GLVertexArray* vaoRsrc);
  void bindReadPixelBuffer(const Buffer* pboRsrc);
  void bindWritePixelBuffer(const Buffer* pboRsrc);
  void bindUniformBuffer(const Buffer* uboRsrc);
  void bindIndexBuffer(const Buffer* iboRsrc);
  void bindIndirectDrawBuffer(const Buffer* indirectRsrc);
  void bindShaderStorageBuffer(const Buffer* ssboRsrc);

  const Texture2d* getBoundTexture2d() const;
  bool hasBoundTexture2d() const;

  const Texture2dArray* getBoundTexture2dArray() const;
  bool hasBoundTexture2dArray() const;

  const Buffer* getBoundVertexBuffer() const;
  bool hasBoundVertexBuffer() const;

  const Framebuffer* getBoundFramebuffer() const;
  bool hasBoundFramebuffer() const;

  const Shader* getBoundShader() const;
  bool hasBoundShader() const;

  const GLVertexArray* getBoundVertexArray() const;
  bool hasBoundVertexArray() const;

  const Buffer* getBoundReadPixelBuffer() const;
  bool hasBoundReadPixelBuffer() const;

  const Buffer* getBoundWritePixelBuffer() const;
  bool hasBoundWritePixelBuffer() const;

  const Buffer* getBoundUniformBuffer() const;
  bool hasBoundUniformBuffer() const;

  const Buffer* getBoundIndexBuffer() const;
  bool hasBoundIndexBuffer() const;

  const Buffer* getBoundIndirectDrawBuffer() const;
  bool hasBoundIndirectDrawBuffer() const;

  const Buffer* getBoundIndirectDrawVertexBuffer() const;
  bool hasBoundIndirectDrawVertexBuffer() const;

  const Buffer* getBoundIndirectDrawIndexBuffer() const;
  bool hasBoundIndirectDrawIndexBuffer() const;

  const Buffer* getBoundShaderStorageBuffer() const;
  bool hasBoundShaderStorageBuffer() const;

 private:
  GLBindState();

  friend class ::GfxDriver::GL::OpenGLContext;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_STATE_GLBINDSTATE_H_
