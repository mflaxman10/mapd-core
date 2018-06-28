#ifndef QUERYRENDERER_MARKS_POLYMARK_H_
#define QUERYRENDERER_MARKS_POLYMARK_H_

#include "BaseMark.h"

namespace QueryRenderer {

class PolyMark : public BaseMark {
 public:
  PolyMark(const rapidjson::Value& obj, const rapidjson::Pointer& objPath, const QueryRendererContextShPtr& ctx);
  ~PolyMark();

  bool draw(::Rendering::GL::GLRenderer* renderer, const GpuId& gpuId) final;

  operator std::string() const final;

 private:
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

  BaseRenderPropertySet _usedFillProps;
  BaseRenderPropertySet _usedStrokeProps;
  BaseRenderPropertyConstSet _usedFillPropsConst;
  BaseRenderPropertyConstSet _usedStrokePropsConst;

  void _dataRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr) final;
  bool _doFill();
  bool _doStroke();
  std::set<const BaseRenderProperty*> _getUsedProps() const final;
  void _initPropertiesFromJSONObj(const rapidjson::Value& obj,
                                  const rapidjson::Pointer& objPath,
                                  const bool dataChanged,
                                  const bool init) final;

  void _buildShaderSrc(std::vector<std::string>& shaderSrcs,
                       const BaseRenderPropertyConstSet& props,
                       const std::string& ssboName,
                       const std::string& ssboInstanceName);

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

  static void _buildAttrMap(const GpuId& gpuId,
                            const PropMap& vboProps,
                            ::Rendering::GL::Resources::GLShader* activeShader,
                            ::Rendering::GL::Resources::VboLayoutAttrToShaderAttrMap& attrMap);

  enum StencilThenCoverStage {
    kStencilThenCoverStage_Start,
    kStencilThenCoverStage_Stencil,
    kStencilThenCoverStage_Cover,
    kStencilThenCoverStage_Finish
  };

  void _configureRendererForStencilThenCoverStage(::Rendering::GL::GLRenderer* renderer,
                                                  StencilThenCoverStage eStencilThenCoverStage);
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_MARKS_POLYMARK_H_
