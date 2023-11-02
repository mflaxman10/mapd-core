#pragma once

#include "QueryRenderer/Marks/BaseMark.h"

#include "QueryRenderer/Marks/MarkProjectionShaderPolicy.h"
#include "QueryRenderer/Marks/RenderProperty.h"

namespace QueryRenderer {

class Mesh2dMark : public BaseMark {
 public:
  Mesh2dMark(const JSONLocation& obj_loc, QueryRendererContext& ctx);
  ~Mesh2dMark() override = default;

  bool draw(const gfx::DeviceContext& device_ctx,
            const PerGpuData& mark_gpu_data,
            gfx::Framebuffer& framebuffer,
            const int accumulator_index) final;

  operator std::string() const final;

 private:
  BaseRenderPropertySet used_props_;
  BaseRenderPropertyConstSet used_props_const_;

  std::unique_ptr<MarkProjectionShaderPolicy> projection_policy_;

  gfx::PipelineDescriptorUqPtr pipeline_descriptor_;

  BaseRenderPropertyConstSet getUsedProps() const final;
  void initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                 const bool data_changed,
                                 const bool init) final;

  void updateShader() final;
  void setUniformAttributes(PerGpuData& mark_gpu_data) final;

  void buildPipelineDescriptors() final;
  void buildPipelines(PerGpuData& gpu_data) final;
  void buildFillPrimitiveAssemblies(PerGpuData& gpu_data) final;
  void updateRenderPropertyGpuResources(const std::vector<GpuId>& add_gpus,
                                        const std::vector<GpuId>& remove_gpus) final;
};

}  // namespace QueryRenderer
