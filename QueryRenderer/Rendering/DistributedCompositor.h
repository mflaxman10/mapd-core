#pragma once

#include <array>

#include "GfxDriver/Pipeline/Types.h"
#include "GfxDriver/Resources/Types.h"
#include "GfxDriver/ShaderCompiler/Types.h"
#include "QueryRenderer/Interface/Distributed/RawRenderData.h"
#include "QueryRenderer/Rendering/QueryFramebuffer.h"

namespace QueryRenderer {

class DistributedCompositor {
 public:
  DistributedCompositor(const GlobalRenderContext& global_context,
                        QueryFramebuffer& framebuffer);
  ~DistributedCompositor();

  const gfx::DeviceContext& getDeviceContext() const;
  QueryFramebuffer* getFramebuffer() { return &framebuffer_; }

  uint32_t getWidth() const;
  uint32_t getHeight() const;

  void prepareRenderTargets(const uint32_t width, const uint32_t height);
  void render(QueryRendererContext& ctx,
              const std::vector<RawRenderData>& pixel_data,
              const uint32_t width,
              const uint32_t height);

 private:
  const GlobalRenderContext& global_context_;
  const gfx::DeviceContext& device_context_;

  QueryFramebuffer& framebuffer_;

  gfx::MaterialUqPtr compositor_material_;

  gfx::resource_ptr<gfx::Texture> rgba_texture_array_;
  gfx::resource_ptr<gfx::Texture> id1a_texture_;
  gfx::resource_ptr<gfx::Texture> id1b_texture_;
  gfx::resource_ptr<gfx::Texture> id2_texture_;

  gfx::MaterialUqPtr accumulator_material_;
  gfx::resource_ptr<gfx::Texture> accumulation_copy_texture_array_;
  gfx::resource_ptr<gfx::Texture> accumulation_texture_array_;

  gfx::PipelineDescriptorUqPtr compositor_pipeline_descriptor_;
  gfx::PipelineDescriptorUqPtr accumulator_pipeline_descriptor_;
  gfx::resource_ptr<gfx::GraphicsPipeline> compositor_pipeline_;
  gfx::resource_ptr<gfx::GraphicsPipeline> accumulator_pipeline_;

  gfx::RasterSampleCount raster_sample_count_;

  // TODO(croot): do depth

  void initResources();
  void destroyResources();
  void initBaseCompositorMaterialBindingCache();
  void initAccumMaterialBindingCache();
  void combineAccumulationLayers(
      const std::vector<RawRenderData>::const_iterator& start_data_itr,
      const std::vector<RawRenderData>::const_iterator& end_data_itr,
      const int layer_index);
};

}  // namespace QueryRenderer
