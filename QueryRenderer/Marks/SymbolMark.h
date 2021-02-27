#pragma once

#include "QueryRenderer/Marks/BaseMark.h"

namespace QueryRenderer {

class SymbolMark : public BaseMark {
 public:
  SymbolMark(const JSONLocation& obj_loc, QueryRendererContext& ctx);
  ~SymbolMark() override;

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
  EnumRenderProperty line_join_;
  RenderProperty<float> miter_limit_;

  CoordDimensionTypes pos_dim_types_;

  BaseRenderPropertySet used_fill_props_;
  BaseRenderPropertySet used_stroke_props_;
  BaseRenderPropertyConstSet used_fill_props_const_;
  BaseRenderPropertyConstSet used_stroke_props_const_;

  static std::vector<gfx::IndirectDrawIndexData> geom_fill_data;
  static std::vector<gfx::IndirectDrawVertexData> geom_stroke_data;

  enum DrawStage { kFill0, kFill1, kStroke0, kStroke1 };
  gfx::PipelineDescriptorUqPtr pipeline_descriptor_;

  BaseRenderPropertyConstSet getUsedProps() const final;
  void initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                 const bool data_changed,
                                 const bool init) final;

  bool doFill();
  bool doStroke();
  void buildShaders(ShaderBuilderVector& builders,
                    const BaseRenderPropertyConstSet& props);

  // Only the vertex shader uses subroutines
  void buildSubroutineBindings(ShaderBuilder& builder,
                               const BaseRenderPropertyConstSet& props);

  void updateShader() final;
  void setUniformAttributes(PerGpuData& mark_gpu_data) final;
  void setUniformAttributes(const BaseRenderPropertyConstSet& props,
                            gfx::Material& active_material);

  void buildPipelineDescriptors() final;
  void buildPipelines(PerGpuData& gpu_data) final;
  void buildFillPrimitiveAssemblies(PerGpuData& gpu_data) final;
  void buildStrokePrimitiveAssemblies(PerGpuData& gpu_data) final;

  void updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                        const std::set<GpuId>& used_gpus,
                                        const std::set<GpuId>& unused_gpus) final;
};

}  // namespace QueryRenderer
