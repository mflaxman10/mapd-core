#ifndef QUERYRENDERER_DISTRIBUTEDRENDERBUFFERCOMPOSITOR_H_
#define QUERYRENDERER_DISTRIBUTEDRENDERBUFFERCOMPOSITOR_H_

#include "QueryFramebuffer.h"

#include <GfxDriver/Drivers/GL/Resources/Types.h>
#include <GfxDriver/ShaderCompiler/Types.h>

#include "../RenderQueryExecuteTypes.h"

#include <array>

namespace QueryRenderer {
class DistributedRenderBufferCompositor {
 public:
  DistributedRenderBufferCompositor(
      QueryFramebuffer& framebuffer,
      ::GfxDriver::ShaderCompiler::ShaderManager& shaderMgr);
  ~DistributedRenderBufferCompositor();

  const ::GfxDriver::DeviceContext& getDeviceContext() const;
  QueryFramebuffer* getFramebufferPtr() { return &_framebuffer; }

  size_t getWidth() const;
  size_t getHeight() const;

  void resize(const size_t width, const size_t height);
  void render(QueryRendererContext& ctx, const std::vector<RawRenderData>& pixelData);

 private:
  QueryFramebuffer& _framebuffer;

  ::GfxDriver::ShaderCompiler::ShaderManager& _shaderMgr;

  ::GfxDriver::GL::GLVertexBufferShPtr _rectvbo;
  ::GfxDriver::GL::GLShaderShPtr _shader;
  ::GfxDriver::GL::GLVertexArrayShPtr _vao;

  ::GfxDriver::GL::GLTexture2dArrayShPtr _rgbaTextureArray;
  ::GfxDriver::GL::GLTexture2dShPtr _id1ATexture;
  ::GfxDriver::GL::GLTexture2dShPtr _id1BTexture;
  ::GfxDriver::GL::GLTexture2dShPtr _id2Texture;

  ::GfxDriver::GL::GLShaderShPtr _accumulatorShader;
  ::GfxDriver::GL::GLTexture2dArrayShPtr _accumulationCpTextureArray;
  ::GfxDriver::GL::GLTexture2dArrayShPtr _accumulationTextureArray;

  uint32_t _numSamples;

  // TODO(croot): do depth

  void _initResources();
  void _combineAccumulationLayers(
      const ::GfxDriver::DeviceContext& deviceContext,
      const std::vector<RawRenderData>::const_iterator& startDataItr,
      const std::vector<RawRenderData>::const_iterator& endDataItr,
      const RawPassData& startAccumPassData,
      const int layerIdx);
};
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_DISTRIBUTEDRENDERBUFFERCOMPOSITOR_H_
