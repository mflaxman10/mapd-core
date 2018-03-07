#ifndef QUERYRENDERER_DISTRIBUTEDRENDERBUFFERCOMPOSITOR_H_
#define QUERYRENDERER_DISTRIBUTEDRENDERBUFFERCOMPOSITOR_H_

#include "../RenderQueryExecuteTypes.h"
#include "QueryFramebuffer.h"
#include <Rendering/Renderer/GL/Resources/Types.h>
#include <array>

namespace QueryRenderer {
class DistributedRenderBufferCompositor {
 public:
  DistributedRenderBufferCompositor(const QueryFramebufferShPtr& framebufferPtr, const bool supportsInt64);
  ~DistributedRenderBufferCompositor();

  ::Rendering::GL::GLRenderer* getGLRenderer();
  QueryFramebufferShPtr getFramebufferPtr() { return _framebufferPtr; }

  size_t getWidth() const;
  size_t getHeight() const;

  void resize(const size_t width, const size_t height);
  void render(const QueryRendererContextShPtr& ctx, const std::vector<RawRenderData>& pixelData);

 private:
  QueryFramebufferShPtr _framebufferPtr;

  ::Rendering::GL::Resources::GLVertexBufferShPtr _rectvbo;
  ::Rendering::GL::Resources::GLShaderShPtr _shader;
  ::Rendering::GL::Resources::GLVertexArrayShPtr _vao;

  ::Rendering::GL::Resources::GLTexture2dShPtr _rgbaTexture;
  ::Rendering::GL::Resources::GLTexture2dShPtr _id1ATexture;
  ::Rendering::GL::Resources::GLTexture2dShPtr _id1BTexture;
  ::Rendering::GL::Resources::GLTexture2dShPtr _id2Texture;

  ::Rendering::GL::Resources::GLShaderShPtr _accumulatorShader;
  ::Rendering::GL::Resources::GLTexture2dArrayShPtr _accumulationCpTextureArray;
  ::Rendering::GL::Resources::GLTexture2dArrayShPtr _accumulationTextureArray;
  ::Rendering::GL::Resources::GLPixelBuffer2dShPtr _clearPboPtr;

  // TODO(croot): do depth

  void _initResources(const bool supportsInt64);
  void _combineAccumulationLayers(::Rendering::GL::GLRenderer* renderer,
                                  const std::vector<RawRenderData>::const_iterator& startDataItr,
                                  const std::vector<RawRenderData>::const_iterator& endDataItr,
                                  const RawPassData& startAccumPassData,
                                  const int layerIdx);
};
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_DISTRIBUTEDRENDERBUFFERCOMPOSITOR_H_
