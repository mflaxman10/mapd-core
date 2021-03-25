#pragma once

#include "QueryRenderer/Marks/BaseMark.h"

namespace QueryRenderer {

class SymbolMark_Proc : public BaseMark {
 public:
  SymbolMark_Proc(const JSONLocation& obj_loc, QueryRendererContext& ctx);
  ~SymbolMark_Proc() override;

  bool draw(const gfx::DeviceContext& device_ctx,
            const PerGpuData& mark_gpu_data,
            gfx::Framebuffer& framebuffer,
            const int accumulator_index) final;

  std::vector<CoordAttrInfo2d> getCoordProps() const final;

  operator std::string() const final;

  enum class CoordinateType { kPrimary = 0, kSecondary, kCenter };
  enum class DimensionType { kValue = 0, kCoords };
  struct CoordDimensionTypes {
    CoordinateType x_type;
    CoordinateType y_type;
    DimensionType width_type;
    DimensionType height_type;

    bool operator==(const CoordDimensionTypes& a) const {
      return x_type == a.x_type && y_type == a.y_type && width_type == a.width_type &&
             height_type == a.height_type;
    }

    bool operator!=(const CoordDimensionTypes& a) const { return !operator==(a); }
  };

 private:
  EnumRenderProperty shape_;
  RenderProperty<float> x2_;
  RenderProperty<float> xc_;
  RenderProperty<float> y2_;
  RenderProperty<float> yc_;
  RenderProperty<float> width_;
  RenderProperty<float> height_;
  RenderProperty<float> angle_;
  EnumRenderProperty angle_unit_;
  ColorRenderProperty fill_color_;
  RenderProperty<float> fill_opacity_;
  ColorRenderProperty stroke_color_;
  RenderProperty<float> stroke_width_;
  RenderProperty<float> stroke_opacity_;

  CoordDimensionTypes pos_dim_types_;

  BaseRenderPropertySet used_props_;
  BaseRenderPropertyConstSet used_props_const_;

  gfx::PipelineDescriptorUqPtr pipeline_descriptor_;

  bool is_binned_heatmap_;

  BaseRenderPropertyConstSet getUsedProps() const final;
  void initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                 const bool data_changed,
                                 const bool init) final;

  bool doFill();
  bool doStroke();
  bool doAngle();

  void updateIsBinnedHeatmap();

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
