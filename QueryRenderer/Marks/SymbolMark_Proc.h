#ifndef QUERYRENDERER_MARKS_SYMBOLMARK_PROC_H_
#define QUERYRENDERER_MARKS_SYMBOLMARK_PROC_H_

#include "BaseMark.h"

namespace QueryRenderer {

class SymbolMark_Proc : public BaseMark {
 public:
  SymbolMark_Proc(const rapidjson::Value& obj,
                  const rapidjson::Pointer& objPath,
                  const QueryRendererContextShPtr& ctx);
  ~SymbolMark_Proc();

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

  CoordDimensionTypes _posDimTypes;

  BaseRenderPropertySet _usedProps;
  BaseRenderPropertyConstSet _usedPropsConst;

  BaseRenderPropertyConstSet _getUsedProps() const final;
  void _initPropertiesFromJSONObj(const rapidjson::Value& obj,
                                  const rapidjson::Pointer& objPath,
                                  const bool dataChanged,
                                  const bool init) final;

  bool _doFill();
  bool _doStroke();
  bool _doStandardBlend();

  void _updateShader() final;

  void _buildFillVAO(const GpuId& gpuId,
                     ::GfxDriver::GL::OpenGLContext* glContext,
                     ::GfxDriver::GL::GLResourceManagerShPtr& rsrcMgr,
                     PerGpuData& gpuData) final;

  void _bindUniformProperties(::GfxDriver::GL::GLShader* activeShader);

  void _updateRenderPropertyGpuResources(const QueryRendererContext* ctx,
                                         const std::set<GpuId>& usedGpus,
                                         const std::set<GpuId>& unusedGpus) final;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_MARKS_SYMBOLMARK_PROC_H_
