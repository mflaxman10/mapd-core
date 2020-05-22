#pragma once

#include "BaseMark.h"

namespace QueryRenderer {

class SymbolMark_Proc : public BaseMark {
 public:
  SymbolMark_Proc(const JSONLocation& obj_loc, QueryRendererContext& ctx);
  ~SymbolMark_Proc() override;

  bool draw(const GfxDriver::DeviceContext& deviceContext,
            const PerGpuData& markGpuData) final;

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

  CoordDimensionTypes _posDimTypes;

  BaseRenderPropertySet _usedProps;
  BaseRenderPropertyConstSet _usedPropsConst;

  gfx::PipelineDescriptorUqPtr _pipelineDescriptor;

  BaseRenderPropertyConstSet _getUsedProps() const final;
  void _initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                  const bool dataChanged,
                                  const bool init) final;

  bool _doFill();
  bool _doStroke();
  bool _doAngle();
  bool _doStandardBlend();

  void _updateShader() final;

  void _buildPipelineDescriptors() final;
  void _buildPipelines(PerGpuData& gpuData) final;
  void _buildFillPrimitiveAssemblies(PerGpuData& gpuData) final;
  void _bindUniformProperties(const GfxDriver::DeviceContext& device_ctx,
                              GfxDriver::Material& activeMaterial,
                              uint32_t viewport_width,
                              uint32_t viewport_height);
  void _updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                         const std::set<GpuId>& usedGpus,
                                         const std::set<GpuId>& unusedGpus) final;
};

}  // namespace QueryRenderer
