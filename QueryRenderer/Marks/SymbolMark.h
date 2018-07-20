#ifndef QUERYRENDERER_MARKS_SYMBOLMARK_H_
#define QUERYRENDERER_MARKS_SYMBOLMARK_H_

#include "BaseMark.h"

namespace QueryRenderer {

class SymbolMark : public BaseMark {
 public:
  SymbolMark(const rapidjson::Value& obj,
             const rapidjson::Pointer& objPath,
             const QueryRendererContextShPtr& ctx);
  ~SymbolMark();

  bool draw(::Rendering::GL::GLRenderer* renderer, const GpuId& gpuId) final;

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
  rapidjson::Pointer _shapeJsonPath;

  RenderProperty<float> _x2;
  rapidjson::Pointer _x2JsonPath;

  RenderProperty<float> _xc;
  rapidjson::Pointer _xcJsonPath;

  RenderProperty<float> _y2;
  rapidjson::Pointer _y2JsonPath;

  RenderProperty<float> _yc;
  rapidjson::Pointer _ycJsonPath;

  RenderProperty<float> _width;
  rapidjson::Pointer _widthJsonPath;

  RenderProperty<float> _height;
  rapidjson::Pointer _heightJsonPath;

  ColorRenderProperty _fillColor;
  rapidjson::Pointer _fillColorJsonPath;

  RenderProperty<float> _fillOpacity;
  rapidjson::Pointer _fillOpacityJsonPath;

  ColorRenderProperty _strokeColor;
  rapidjson::Pointer _strokeColorJsonPath;

  RenderProperty<float> _strokeWidth;
  rapidjson::Pointer _strokeWidthJsonPath;

  RenderProperty<float> _strokeOpacity;
  rapidjson::Pointer _strokeOpacityJsonPath;

  EnumRenderProperty _lineJoin;
  rapidjson::Pointer _lineJoinJsonPath;

  RenderProperty<float> _miterLimit;
  rapidjson::Pointer _miterLimitJsonPath;

  CoordDimensionTypes _posDimTypes;

  BaseRenderPropertySet _usedFillProps;
  BaseRenderPropertySet _usedStrokeProps;
  BaseRenderPropertyConstSet _usedFillPropsConst;
  BaseRenderPropertyConstSet _usedStrokePropsConst;

  static std::vector<::Rendering::GL::Resources::IndirectDrawIndexData> geomFillData;
  static std::vector<::Rendering::GL::Resources::IndirectDrawVertexData> geomStrokeData;

  BaseRenderPropertyConstSet _getUsedProps() const final;
  void _initPropertiesFromJSONObj(const rapidjson::Value& obj,
                                  const rapidjson::Pointer& objPath,
                                  const bool dataChanged,
                                  const bool init) final;

  bool _doFill();
  bool _doStroke();
  void _buildShaderSrc(std::vector<std::string>& shaderSrcs,
                       const BaseRenderPropertyConstSet& props,
                       const std::string& ssboName = "",
                       const std::string& ssboInstanceName = "");

  void _updateShader() final;

  void _buildFillVAO(const GpuId& gpuId,
                     ::Rendering::GL::GLRenderer* renderer,
                     ::Rendering::GL::GLResourceManagerShPtr& rsrcMgr,
                     PerGpuData& gpuData) final;
  void _buildStrokeVAO(const GpuId& gpuId,
                       ::Rendering::GL::GLRenderer* renderer,
                       ::Rendering::GL::GLResourceManagerShPtr& rsrcMgr,
                       PerGpuData& gpuData) final;

  void _bindUniformProperties(::Rendering::GL::Resources::GLShader* activeShader,
                              const BaseRenderPropertyConstSet& props,
                              const bool isFillPass);

  void _updateRenderPropertyGpuResources(const QueryRendererContext* ctx,
                                         const std::set<GpuId>& usedGpus,
                                         const std::set<GpuId>& unusedGpus) final;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_MARKS_SYMBOLMARK_H_
