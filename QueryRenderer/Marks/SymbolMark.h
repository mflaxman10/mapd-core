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

  bool draw(::GfxDriver::GL::OpenGLContext* glContext, const GpuId& gpuId) final;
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

  static std::vector<::GfxDriver::GL::IndirectDrawIndexData> geomFillData;
  static std::vector<::GfxDriver::GL::IndirectDrawVertexData> geomStrokeData;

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
                     ::GfxDriver::GL::OpenGLContext* glContext,
                     ::GfxDriver::GL::GLResourceManagerShPtr& rsrcMgr,
                     PerGpuData& gpuData) final;
  void _buildStrokeVAO(const GpuId& gpuId,
                       ::GfxDriver::GL::OpenGLContext* glContext,
                       ::GfxDriver::GL::GLResourceManagerShPtr& rsrcMgr,
                       PerGpuData& gpuData) final;

  void _bindUniformProperties(::GfxDriver::GL::GLShader* activeShader,
                              const BaseRenderPropertyConstSet& props,
                              const bool isFillPass);

  void _updateRenderPropertyGpuResources(const QueryRendererContext* ctx,
                                         const std::set<GpuId>& usedGpus,
                                         const std::set<GpuId>& unusedGpus) final;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_MARKS_SYMBOLMARK_H_
