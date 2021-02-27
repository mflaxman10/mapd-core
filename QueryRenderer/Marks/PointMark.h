#pragma once

#include "QueryRenderer/Marks/BaseMark.h"

namespace QueryRenderer {

class PointMark : public BaseMark {
 public:
  PointMark(const JSONLocation& obj_loc, QueryRendererContext& ctx);
  ~PointMark() override;

  bool draw(const gfx::DeviceContext& device_ctx,
            const PerGpuData& mark_gpu_data,
            gfx::Framebuffer& framebuffer,
            const int accumulator_index) final;

  operator std::string() const final;

 private:
  RenderProperty<float> size_;
  ColorRenderProperty fill_color_;
  RenderProperty<float> fill_opacity_;

  BaseRenderPropertySet used_props_;
  BaseRenderPropertyConstSet used_props_const_;

  gfx::PipelineDescriptorUqPtr pipeline_descriptor_;

  bool doFill() const;
  BaseRenderPropertyConstSet getUsedProps() const final;
  void initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                 const bool data_changed,
                                 const bool init) final;
  void updateShader() final;
  void setUniformAttributes(PerGpuData& mark_gpu_data) final;

  void buildPipelineDescriptors() final;
  void buildPipelines(PerGpuData& gpu_data) final;
  void buildFillPrimitiveAssemblies(PerGpuData& gpu_data) final;

  void updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                        const std::set<GpuId>& used_gpus,
                                        const std::set<GpuId>& unused_gpus) final;
};

}  // namespace QueryRenderer
