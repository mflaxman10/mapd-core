#ifndef QUERYRENDERER_MARKS_LINEMARK_H_
#define QUERYRENDERER_MARKS_LINEMARK_H_

#include "BaseMark.h"

namespace QueryRenderer {

class LineMark : public BaseMark {
 public:
  LineMark(const rapidjson::Value& obj, const rapidjson::Pointer& objpath, const QueryRendererContextShPtr& ctx);
  ~LineMark();

  bool draw(::Rendering::GL::GLRenderer* renderer, const GpuId& gpuId) final;

  operator std::string() const final;

 private:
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

  BaseRenderPropertySet _usedProps;
  BaseRenderPropertyConstSet _usedPropsConst;

  void _dataRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr) final;
  bool _doStroke();
  BaseRenderPropertyConstSet _getUsedProps() const final;
  void _initPropertiesFromJSONObj(const rapidjson::Value& obj,
                                  const rapidjson::Pointer& objPath,
                                  const bool dataChanged,
                                  const bool init) final;
  void _buildShaderSrc(std::vector<std::string>& shaderSrcs,
                       const BaseRenderPropertyConstSet& props,
                       const std::string& ssboName,
                       const std::string& ssboInstanceName);

  void _updateShader() final;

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

  static void _buildVAOData(const GpuId& gpuId,
                            const PropMap& vboProps,
                            const QueryDataTableShPtr& dataPtr,
                            ::Rendering::GL::Resources::GLShader* activeShader,
                            ::Rendering::GL::Resources::VboLayoutAttrToShaderAttrMap& attrMap,
                            ::Rendering::GL::Resources::GLIndexBufferShPtr& ibo);
};

};  // namespace QueryRenderer

#endif  // QUERYRENDERER_MARKS_LINEMARK_H_
