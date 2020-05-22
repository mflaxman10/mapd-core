#ifndef QUERYRENDERER_MARKS_LINEMARK_H_
#define QUERYRENDERER_MARKS_LINEMARK_H_

#include "BaseMark.h"

namespace QueryRenderer {

class LineMark : public BaseMark {
 public:
  LineMark(const JSONLocation& obj_loc, QueryRendererContext& ctx);
  ~LineMark() override;

  bool draw(const GfxDriver::DeviceContext& deviceContext,
            const PerGpuData& markGpuData) final;

  operator std::string() const final;

 private:
  ColorRenderProperty _strokeColor;
  RenderProperty<float> _strokeWidth;
  RenderProperty<float> _strokeOpacity;
  EnumRenderProperty _lineJoin;
  RenderProperty<float> _miterLimit;

  BaseRenderPropertySet _usedProps;
  BaseRenderPropertyConstSet _usedPropsConst;

  gfx::PipelineDescriptorUqPtr _pipelineDescriptor;

  void _dataRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr) final;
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

  void _buildPipelineDescriptors() final;
  void _buildPipelines(PerGpuData& gpuData) final;
  void _buildStrokePrimitiveAssemblies(PerGpuData& gpuData) final;

  void _buildSubroutineBindings(ShaderBuilder& builder);

  void _bindUniformProperties(GfxDriver::Material& activeMaterial,
                              const BaseRenderPropertyConstSet& props);

  void _updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                         const std::set<GpuId>& usedGpus,
                                         const std::set<GpuId>& unusedGpus) final;

  static void _buildPrimitiveAssemblyData(
      const GpuId& gpuId,
      const BaseRenderPropertyConstSet& vboProps,
      const QueryDataTableShPtr& dataPtr,
      GfxDriver::Material& activeMaterial,
      GfxDriver::VboLayoutAttrToShaderAttrMap& attrMap,
      GfxDriver::IndexBuffer*& ibo);
};

};  // namespace QueryRenderer

#endif  // QUERYRENDERER_MARKS_LINEMARK_H_
