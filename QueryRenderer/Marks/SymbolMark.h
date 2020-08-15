#pragma once

#include "QueryRenderer/Marks/BaseMark.h"

namespace QueryRenderer {

class SymbolMark : public BaseMark {
 public:
  SymbolMark(const JSONLocation& obj_loc, QueryRendererContext& ctx);
  ~SymbolMark() override;

  bool draw(const GfxDriver::DeviceContext& deviceContext,
            const PerGpuData& markGpuData,
            GfxDriver::Framebuffer& framebuffer) final;
  std::vector<CoordAttrInfo2d> getCoordProps() const final;

  operator std::string() const final;

  enum class CoordinateType { PRIMARY = 0, SECONDARY, CENTER };
  enum class DimensionType { VALUE = 0, COORDS };
  struct CoordDimensionTypes {
    CoordinateType xType;
    CoordinateType yType;
    DimensionType widthType;
    DimensionType heightType;

    bool operator==(const CoordDimensionTypes& a) const {
      return xType == a.xType && yType == a.yType && widthType == a.widthType &&
             heightType == a.heightType;
    }

    bool operator!=(const CoordDimensionTypes& a) const { return !operator==(a); }
  };

 private:
  EnumRenderProperty _shape;
  RenderProperty<float> _x2;
  RenderProperty<float> _xc;
  RenderProperty<float> _y2;
  RenderProperty<float> _yc;
  RenderProperty<float> _width;
  RenderProperty<float> _height;
  RenderProperty<float> _angle;
  EnumRenderProperty _angleUnit;
  ColorRenderProperty _fillColor;
  RenderProperty<float> _fillOpacity;
  ColorRenderProperty _strokeColor;
  RenderProperty<float> _strokeWidth;
  RenderProperty<float> _strokeOpacity;
  EnumRenderProperty _lineJoin;
  RenderProperty<float> _miterLimit;

  CoordDimensionTypes _posDimTypes;

  BaseRenderPropertySet _usedFillProps;
  BaseRenderPropertySet _usedStrokeProps;
  BaseRenderPropertyConstSet _usedFillPropsConst;
  BaseRenderPropertyConstSet _usedStrokePropsConst;

  static std::vector<GfxDriver::IndirectDrawIndexData> geomFillData;
  static std::vector<GfxDriver::IndirectDrawVertexData> geomStrokeData;

  enum DrawStage { kFill0, kFill1, kStroke0, kStroke1 };
  gfx::PipelineDescriptorUqPtr _pipelineDescriptor;

  BaseRenderPropertyConstSet _getUsedProps() const final;
  void _initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                  const bool dataChanged,
                                  const bool init) final;

  bool _doFill();
  bool _doStroke();
  void _buildShaders(ShaderBuilderVector& builders,
                     const BaseRenderPropertyConstSet& props);

  // Only the vertex shader uses subroutines
  void _buildSubroutineBindings(ShaderBuilder& builder,
                                const BaseRenderPropertyConstSet& props);

  void _updateShader() final;
  void _setUniformAttributes(PerGpuData& markGpuData) final;
  void _setUniformAttributes(const BaseRenderPropertyConstSet& props,
                             GfxDriver::Material& activeMaterial);

  void _buildPipelineDescriptors() final;
  void _buildPipelines(PerGpuData& gpuData) final;
  void _buildFillPrimitiveAssemblies(PerGpuData& gpuData) final;
  void _buildStrokePrimitiveAssemblies(PerGpuData& gpuData) final;

  void _updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                         const std::set<GpuId>& usedGpus,
                                         const std::set<GpuId>& unusedGpus) final;
};

}  // namespace QueryRenderer
