#pragma once

#include "QueryRenderer/Marks/BaseMark.h"

#include "QueryRenderer/Marks/RenderProperty.h"

namespace QueryRenderer {

class WindBarbMark : public BaseMark {
 public:
  WindBarbMark(const JSONLocation& obj_loc, QueryRendererContext& ctx);
  ~WindBarbMark() override;

  bool draw(const gfx::DeviceContext& device_ctx,
            const PerGpuData& mark_gpu_data,
            gfx::Framebuffer& framebuffer,
            const int accumulator_index) final;

  operator std::string() const final;

 private:
  RenderProperty<float> size_;
  RenderProperty<float> speed_;
  RenderProperty<float> direction_;
  RenderProperty<float> anchor_scale_;
  BoolRenderProperty do_quantize_direction_;
  ColorRenderProperty fill_color_;
  ColorRenderProperty stroke_color_;
  RenderProperty<float> stroke_width_;

  BaseRenderPropertySet used_props_;
  BaseRenderPropertyConstSet used_props_const_;

  gfx::PipelineDescriptorUqPtr pipeline_descriptor_;

  BaseRenderPropertyConstSet getUsedProps() const final;
  void initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                 const bool data_changed,
                                 const bool init) final;

  bool doFill() const;
  bool doStroke() const;
  void updateShader() final;
  void setUniformAttributes(PerGpuData& mark_gpu_data) final;

  void buildPipelineDescriptors() final;
  void buildPipelines(PerGpuData& gpu_data) final;
  void buildFillPrimitiveAssemblies(PerGpuData& gpu_data) final;
  void updateRenderPropertyGpuResources(const std::vector<GpuId>& add_gpus,
                                        const std::vector<GpuId>& remove_gpus) final;
};

}  // namespace QueryRenderer
