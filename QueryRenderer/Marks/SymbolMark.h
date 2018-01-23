#ifndef QUERYRENDERER_MARKS_SYMBOLMARK_H_
#define QUERYRENDERER_MARKS_SYMBOLMARK_H_

#include "BaseMark.h"

namespace QueryRenderer {

class SymbolMark : public BaseMark {
 public:
  SymbolMark(const rapidjson::Value& obj, const rapidjson::Pointer& objPath, const QueryRendererContextShPtr& ctx);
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
      return xType == a.xType && yType == a.yType && widthType == a.widthType && heightType == a.heightType;
    }

    bool operator!=(const CoordDimensionTypes& a) const { return !operator==(a); }
  };

 private:
  EnumRenderProperty shape;
  rapidjson::Pointer _shapeJsonPath;

  RenderProperty<float> x;
  rapidjson::Pointer _xJsonPath;

  RenderProperty<float> x2;
  rapidjson::Pointer _x2JsonPath;

  RenderProperty<float> xc;
  rapidjson::Pointer _xcJsonPath;

  RenderProperty<float> y;
  rapidjson::Pointer _yJsonPath;

  RenderProperty<float> y2;
  rapidjson::Pointer _y2JsonPath;

  RenderProperty<float> yc;
  rapidjson::Pointer _ycJsonPath;

  // RenderProperty<float> z;
  // rapidjson::Pointer _zJsonPath;

  RenderProperty<float> width;
  rapidjson::Pointer _widthJsonPath;

  RenderProperty<float> height;
  rapidjson::Pointer _heightJsonPath;

  // RenderProperty<float> size;
  // rapidjson::Pointer _sizeJsonPath;

  RenderProperty<uint64_t> id;
  rapidjson::Pointer _idJsonPath;

  RenderProperty<float> opacity;
  rapidjson::Pointer _opacityJsonPath;

  ColorRenderProperty fillColor;
  rapidjson::Pointer _fillColorJsonPath;

  RenderProperty<float> fillOpacity;
  rapidjson::Pointer _fillOpacityJsonPath;

  ColorRenderProperty strokeColor;
  rapidjson::Pointer _strokeColorJsonPath;

  RenderProperty<float> strokeWidth;
  rapidjson::Pointer _strokeWidthJsonPath;

  RenderProperty<float> strokeOpacity;
  rapidjson::Pointer _strokeOpacityJsonPath;

  EnumRenderProperty lineJoin;
  rapidjson::Pointer _lineJoinJsonPath;

  RenderProperty<float> miterLimit;
  rapidjson::Pointer _miterLimitJsonPath;

  CoordDimensionTypes _posDimTypes;

  std::set<const BaseRenderProperty*> _fillProps;
  std::set<const BaseRenderProperty*> _strokeProps;

  static std::vector<::Rendering::GL::Resources::IndirectDrawIndexData> geomFillData;
  static std::vector<::Rendering::GL::Resources::IndirectDrawVertexData> geomStrokeData;

  std::set<const BaseRenderProperty*> _getUsedProps() const final;
  void _initPropertiesFromJSONObj(const rapidjson::Value& obj,
                                  const rapidjson::Pointer& objPath,
                                  const bool dataChanged,
                                  const bool init) final;

  bool _doFill();
  bool _doStroke();
  void _buildShaderSrc(std::vector<std::string>& shaderSrcs,
                       std::vector<BaseRenderProperty*>& props,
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
                              const std::set<const BaseRenderProperty*>& props,
                              const bool isFillPass);

  void _updateRenderPropertyGpuResources(const QueryRendererContext* ctx,
                                         const std::set<GpuId>& usedGpus,
                                         const std::set<GpuId>& unusedGpus) final;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_MARKS_SYMBOLMARK_H_
