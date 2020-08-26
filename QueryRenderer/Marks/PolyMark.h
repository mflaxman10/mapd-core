#ifndef QUERYRENDERER_MARKS_POLYMARK_H_
#define QUERYRENDERER_MARKS_POLYMARK_H_

#include "BaseMark.h"

namespace QueryRenderer {

class PolyMark : public BaseMark {
 public:
  PolyMark(const JSONLocation& obj_loc, QueryRendererContext& ctx);
  ~PolyMark() override;

  bool draw(const GfxDriver::DeviceContext& deviceContext,
            const PerGpuData& markGpuData,
            GfxDriver::Framebuffer& framebuffer) final;

  operator std::string() const final;

 private:
  ColorRenderProperty _fillColor;
  RenderProperty<float> _fillOpacity;
  ColorRenderProperty _strokeColor;
  RenderProperty<float> _strokeWidth;
  RenderProperty<float> _strokeOpacity;
  EnumRenderProperty _lineJoin;
  RenderProperty<float> _miterLimit;

  BaseRenderPropertySet _usedFillProps;
  BaseRenderPropertySet _usedStrokeProps;
  BaseRenderPropertyConstSet _usedFillPropsConst;
  BaseRenderPropertyConstSet _usedStrokePropsConst;

  enum DrawStage { kStencil = 0, kCover = 1, kOutline = 2 };
  gfx::PipelineDescriptorUqPtr pipeline_descriptors_[3];

  void _dataRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr) final;
  bool _doFill();
  bool _doStroke();
  BaseRenderPropertyConstSet _getUsedProps() const final;
  void _initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                  const bool dataChanged,
                                  const bool init) final;

  void _buildShaders(ShaderBuilderVector& builders,
                     const BaseRenderPropertyConstSet& props,
                     const std::string& ssboName,
                     const std::string& ssboInstanceName);

  void _updateShader() final;
  void _setUniformAttributes(PerGpuData& gpuData) final;

  void _buildPipelineDescriptors() final;
  void _buildPipelines(PerGpuData& gpuData) final;
  void _buildFillPrimitiveAssemblies(PerGpuData& gpuData) final;
  void _buildStrokePrimitiveAssemblies(PerGpuData& gpuData) final;

  // Only the vertex shader uses subroutines
  void _buildSubroutineBindings(ShaderBuilder& builder,
                                const BaseRenderPropertyConstSet& props);

  void _setUniformAttributes(GfxDriver::Material& activeMaterial,
                             const BaseRenderPropertyConstSet& props,
                             const bool is_stencil_pass);

  void _updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                         const std::set<GpuId>& usedGpus,
                                         const std::set<GpuId>& unusedGpus) final;

  static void _buildAttrMap(const GpuId& gpuId,
                            const BaseRenderPropertyConstSet& vboProps,
                            GfxDriver::Material& activeMaterial,
                            GfxDriver::VboLayoutAttrToShaderAttrMap& attrMap);
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_MARKS_POLYMARK_H_
