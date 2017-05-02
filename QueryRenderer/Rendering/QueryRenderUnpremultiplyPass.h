#ifndef QUERYRENDERER_QUERYRENDERUNPREMULTIPLYPASS_H_
#define QUERYRENDERER_QUERYRENDERUNPREMULTIPLYPASS_H_

#include <Rendering/Renderer/GL/Types.h>
#include <Rendering/Renderer/GL/Resources/Types.h>

#include "QueryFramebuffer.h"

namespace QueryRenderer {

class QueryRenderUnpremultiplyPass {
 public:
  QueryRenderUnpremultiplyPass(::Rendering::GL::GLRendererShPtr& rendererPtr);
  ~QueryRenderUnpremultiplyPass();

  ::Rendering::GL::GLRenderer* getGLRenderer() { return _rendererPtr.get(); }

  void runPass(size_t width, size_t height, ::Rendering::GL::GLRenderer* renderer, QueryFramebufferShPtr& inputFbo);

 private:
  ::Rendering::GL::GLRendererShPtr _rendererPtr;
  ::Rendering::GL::Resources::GLShaderShPtr _unpremultiplyShader;
  ::Rendering::GL::Resources::GLVertexBufferShPtr _rectvbo;
  ::Rendering::GL::Resources::GLVertexArrayShPtr _vao;

  void _initializeRsrcs();
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYRENDERUNPREMULTIPLYPASS_H_
