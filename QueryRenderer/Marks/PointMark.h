#ifndef QUERYRENDERER_MARKS_POINTMARK_H_
#define QUERYRENDERER_MARKS_POINTMARK_H_

#include "BaseMark.h"

namespace QueryRenderer {

class PointMark : public BaseMark {
 public:
  PointMark(const JSONLocation& obj_loc, QueryRendererContext& ctx);
  ~PointMark() override;

  bool draw(const GfxDriver::DeviceContext& deviceContext,
            const PerGpuData& markGpuData) final;

  operator std::string() const final;

 private:
  RenderProperty<float> _size;
  ColorRenderProperty _fillColor;
  RenderProperty<float> _fillOpacity;

  BaseRenderPropertySet _usedProps;
  BaseRenderPropertyConstSet _usedPropsConst;

  BaseRenderPropertyConstSet _getUsedProps() const final;
  void _initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                  const bool dataChanged,
                                  const bool init) final;
  void _updateShader() final;

  void _buildFillPrimitiveAssemblies(PerGpuData& gpuData) final;

  void _bindUniformProperties(::GfxDriver::GL::GLShader* activeShader);

  void _updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                         const std::set<GpuId>& usedGpus,
                                         const std::set<GpuId>& unusedGpus) final;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_MARKS_POINTMARK_H_
