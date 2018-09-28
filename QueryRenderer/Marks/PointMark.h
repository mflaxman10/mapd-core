#ifndef QUERYRENDERER_MARKS_POINTMARK_H_
#define QUERYRENDERER_MARKS_POINTMARK_H_

#include "BaseMark.h"

namespace QueryRenderer {

class PointMark : public BaseMark {
 public:
  PointMark(const rapidjson::Value& obj,
            const rapidjson::Pointer& objPath,
            const QueryRendererContextShPtr& ctx);
  ~PointMark();

  bool draw(::GfxDriver::GL::OpenGLContext* glContext, const GpuId& gpuId) final;

  operator std::string() const final;

 private:
  RenderProperty<float> _size;
  rapidjson::Pointer _sizeJsonPath;

  ColorRenderProperty _fillColor;
  rapidjson::Pointer _fillColorJsonPath;

  RenderProperty<float> _fillOpacity;
  rapidjson::Pointer _fillOpacityJsonPath;

  BaseRenderPropertySet _usedProps;
  BaseRenderPropertyConstSet _usedPropsConst;

  BaseRenderPropertyConstSet _getUsedProps() const final;
  void _initPropertiesFromJSONObj(const rapidjson::Value& obj,
                                  const rapidjson::Pointer& objPath,
                                  const bool dataChanged,
                                  const bool init) final;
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

#endif  // QUERYRENDERER_MARKS_POINTMARK_H_
