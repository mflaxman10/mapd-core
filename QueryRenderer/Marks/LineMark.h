#ifndef QUERYRENDERER_MARKS_LINEMARK_H_
#define QUERYRENDERER_MARKS_LINEMARK_H_

#include "BaseMark.h"

namespace QueryRenderer {

class LineMark : public BaseMark {
 public:
  LineMark(const JSONLocation& obj_loc, QueryRendererContext& ctx);
  ~LineMark() override;

  bool draw(::GfxDriver::GL::OpenGLContext* glContext, const GpuId& gpuId) final;

  operator std::string() const final;

 private:
  ColorRenderProperty _strokeColor;
  RenderProperty<float> _strokeWidth;
  RenderProperty<float> _strokeOpacity;
  EnumRenderProperty _lineJoin;
  RenderProperty<float> _miterLimit;

  BaseRenderPropertySet _usedProps;
  BaseRenderPropertyConstSet _usedPropsConst;

  void _dataRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr) final;
  bool _doStroke();
  BaseRenderPropertyConstSet _getUsedProps() const final;
  void _initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                  const bool dataChanged,
                                  const bool init) final;
  void _buildShaderSrc(std::vector<std::string>& shaderSrcs,
                       const BaseRenderPropertyConstSet& props,
                       const std::string& ssboName,
                       const std::string& ssboInstanceName);

  void _updateShader() final;

  void _buildStrokeVAO(PerGpuData& gpuData) final;

  void _bindUniformProperties(::GfxDriver::GL::GLShader* activeShader,
                              const BaseRenderPropertyConstSet& props,
                              const bool isFillPass);

  void _updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                         const std::set<GpuId>& usedGpus,
                                         const std::set<GpuId>& unusedGpus) final;

  static void _buildVAOData(const GpuId& gpuId,
                            const BaseRenderPropertyConstSet& vboProps,
                            const QueryDataTableShPtr& dataPtr,
                            ::GfxDriver::GL::GLShader* activeShader,
                            ::GfxDriver::GL::VboLayoutAttrToShaderAttrMap& attrMap,
                            ::GfxDriver::GL::GLIndexBufferShPtr& ibo);
};

};  // namespace QueryRenderer

#endif  // QUERYRENDERER_MARKS_LINEMARK_H_
