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
  RenderProperty<float> x;
  rapidjson::Pointer _xJsonPath;

  RenderProperty<float> y;
  rapidjson::Pointer _yJsonPath;

  // RenderProperty<float> z;
  // rapidjson::Pointer _zJsonPath;

  // TODO(adb): Probably can remove all fill-related stuff
  // ColorRenderProperty fillColor;
  // rapidjson::Pointer _fillColorJsonPath;

  RenderProperty<float> opacity;
  rapidjson::Pointer _opacityJsonPath;
  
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

  RenderProperty<uint64_t> id;
  rapidjson::Pointer _idJsonPath;

  std::set<const BaseRenderProperty*> _usedProps;
  std::set<const BaseRenderProperty*> _usedStrokeProps;

  // bool _doFill();
  bool _doStroke();
  std::set<const BaseRenderProperty*> _getUsedProps() const final;
  void _initPropertiesFromJSONObj(const rapidjson::Value& obj,
                                  const rapidjson::Pointer& objPath,
                                  const bool dataChanged,
                                  const bool init) final;
  void _buildShaderSrc(std::vector<std::string>& shaderSrcs,
                       std::vector<BaseRenderProperty*>& props,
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
                              const std::set<const BaseRenderProperty*>& props,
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
