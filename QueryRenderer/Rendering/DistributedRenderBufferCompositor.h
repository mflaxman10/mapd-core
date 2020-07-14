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

  const ::GfxDriver::DeviceContext& getDeviceContext() const;
  QueryFramebuffer* getFramebufferPtr() { return &_framebuffer; }

  uint32_t getWidth() const;
  uint32_t getHeight() const;

  void prepareRenderTargets(const uint32_t width, const uint32_t height);
  void render(QueryRendererContext& ctx, const std::vector<RawRenderData>& pixelData);

 private:
  QueryFramebuffer& _framebuffer;

  GfxDriver::MaterialUqPtr _compositorMaterial;

  GfxDriver::resource_ptr<GfxDriver::Texture2dArray> _rgbaTextureArray;
  GfxDriver::resource_ptr<GfxDriver::Texture2d> _id1ATexture;
  GfxDriver::resource_ptr<GfxDriver::Texture2d> _id1BTexture;
  GfxDriver::resource_ptr<GfxDriver::Texture2d> _id2Texture;

  GfxDriver::MaterialUqPtr _accumulatorMaterial;
  GfxDriver::resource_ptr<GfxDriver::Texture2dArray> _accumulationCpTextureArray;
  GfxDriver::resource_ptr<GfxDriver::Texture2dArray> _accumulationTextureArray;

  GfxDriver::PipelineDescriptorUqPtr _compositorPipelineDescriptor;
  GfxDriver::PipelineDescriptorUqPtr _accumulatorPipelineDescriptor;
  GfxDriver::resource_ptr<GfxDriver::Pipeline> _compositorPipeline;
  GfxDriver::resource_ptr<GfxDriver::Pipeline> _accumulatorPipeline;

  uint32_t _numSamples;

  // TODO(croot): do depth

  void _initResources();
  void _destroyResources();
  void _initBaseCompositorMaterialBindingCache();
  void _initAccumMaterialBindingCache();
  void _combineAccumulationLayers(
      const ::GfxDriver::DeviceContext& deviceContext,
      const std::vector<RawRenderData>::const_iterator& startDataItr,
      const std::vector<RawRenderData>::const_iterator& endDataItr,
      const RawPassData& startAccumPassData,
      const int layerIdx);
};

}  // namespace QueryRenderer
