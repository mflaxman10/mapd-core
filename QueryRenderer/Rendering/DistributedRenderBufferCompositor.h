#pragma once

#include <array>

#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Pipeline/Types.h"
#include "GfxDriver/ShaderCompiler/Types.h"
#include "QueryRenderer/Interface/Distributed/RawRenderData.h"
#include "QueryRenderer/Rendering/QueryFramebuffer.h"

namespace QueryRenderer {

class DistributedRenderBufferCompositor {
 public:
  DistributedRenderBufferCompositor(QueryFramebuffer& framebuffer);
  ~DistributedRenderBufferCompositor();

  const gfx::DeviceContext& getDeviceContext() const;
  QueryFramebuffer* getFramebufferPtr() { return &_framebuffer; }

  uint32_t getWidth() const;
  uint32_t getHeight() const;

  void prepareRenderTargets(const uint32_t width, const uint32_t height);
  void render(QueryRendererContext& ctx, const std::vector<RawRenderData>& pixelData);

 private:
  QueryFramebuffer& _framebuffer;

  gfx::MaterialUqPtr _compositorMaterial;

  gfx::resource_ptr<gfx::Texture2dArray> _rgbaTextureArray;
  gfx::resource_ptr<gfx::Texture2d> _id1ATexture;
  gfx::resource_ptr<gfx::Texture2d> _id1BTexture;
  gfx::resource_ptr<gfx::Texture2d> _id2Texture;

  gfx::MaterialUqPtr _accumulatorMaterial;
  gfx::resource_ptr<gfx::Texture2dArray> _accumulationCpTextureArray;
  gfx::resource_ptr<gfx::Texture2dArray> _accumulationTextureArray;

  gfx::PipelineDescriptorUqPtr _compositorPipelineDescriptor;
  gfx::PipelineDescriptorUqPtr _accumulatorPipelineDescriptor;
  gfx::resource_ptr<gfx::Pipeline> _compositorPipeline;
  gfx::resource_ptr<gfx::Pipeline> _accumulatorPipeline;

  uint32_t _numSamples;

  // TODO(croot): do depth

  void _initResources();
  void _destroyResources();
  void _initBaseCompositorMaterialBindingCache();
  void _initAccumMaterialBindingCache();
  void _combineAccumulationLayers(
      const ::gfx::DeviceContext& deviceContext,
      const std::vector<RawRenderData>::const_iterator& startDataItr,
      const std::vector<RawRenderData>::const_iterator& endDataItr,
      const RawPassData& startAccumPassData,
      const int layerIdx);
};

}  // namespace QueryRenderer
