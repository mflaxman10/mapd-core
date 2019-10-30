#pragma once

#include <array>

#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/ShaderCompiler/Types.h"
#include "QueryRenderer/Interface/Distributed/RawRenderData.h"
#include "QueryRenderer/Rendering/QueryFramebuffer.h"

namespace QueryRenderer {

class DistributedRenderBufferCompositor {
 public:
  DistributedRenderBufferCompositor(QueryFramebuffer& framebuffer,
                                    const GfxDriver::ShaderManager& shaderMgr);
  ~DistributedRenderBufferCompositor();

  const ::GfxDriver::DeviceContext& getDeviceContext() const;
  QueryFramebuffer* getFramebufferPtr() { return &_framebuffer; }

  size_t getWidth() const;
  size_t getHeight() const;

  void resize(const size_t width, const size_t height);
  void render(QueryRendererContext& ctx, const std::vector<RawRenderData>& pixelData);

 private:
  QueryFramebuffer& _framebuffer;

  const GfxDriver::ShaderManager& _shaderMgr;

  GfxDriver::MaterialUqPtr _compositorMaterial;

  GfxDriver::Texture2dArray* _rgbaTextureArray;
  GfxDriver::Texture2d* _id1ATexture;
  GfxDriver::Texture2d* _id1BTexture;
  GfxDriver::Texture2d* _id2Texture;

  GfxDriver::MaterialUqPtr _accumulatorMaterial;
  GfxDriver::Texture2dArray* _accumulationCpTextureArray;
  GfxDriver::Texture2dArray* _accumulationTextureArray;

  uint32_t _numSamples;

  // TODO(croot): do depth

  void _initResources();
  void _destroyResources();
  void _combineAccumulationLayers(
      const ::GfxDriver::DeviceContext& deviceContext,
      const std::vector<RawRenderData>::const_iterator& startDataItr,
      const std::vector<RawRenderData>::const_iterator& endDataItr,
      const RawPassData& startAccumPassData,
      const int layerIdx);
};

}  // namespace QueryRenderer
