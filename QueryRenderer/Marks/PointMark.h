#pragma once

#include "QueryRenderer/Marks/BaseMark.h"

namespace QueryRenderer {

class PointMark : public BaseMark {
 public:
  PointMark(const JSONLocation& obj_loc, QueryRendererContext& ctx);
  ~PointMark() override;

  bool draw(const GfxDriver::DeviceContext& deviceContext,
            const PerGpuData& markGpuData,
            GfxDriver::Framebuffer& framebuffer) final;

  operator std::string() const final;

 private:
  RenderProperty<float> _size;
  ColorRenderProperty _fillColor;
  RenderProperty<float> _fillOpacity;

  BaseRenderPropertySet _usedProps;
  BaseRenderPropertyConstSet _usedPropsConst;

  gfx::PipelineDescriptorUqPtr _pipelineDescriptor;

  BaseRenderPropertyConstSet _getUsedProps() const final;
  void _initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                  const bool dataChanged,
                                  const bool init) final;
  void _updateShader() final;
  void _setUniformAttributes(PerGpuData& markGpuData) final;

  void _buildPipelineDescriptors() final;
  void _buildPipelines(PerGpuData& gpuData) final;
  void _buildFillPrimitiveAssemblies(PerGpuData& gpuData) final;

  void _updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                         const std::set<GpuId>& usedGpus,
                                         const std::set<GpuId>& unusedGpus) final;
};

}  // namespace QueryRenderer
