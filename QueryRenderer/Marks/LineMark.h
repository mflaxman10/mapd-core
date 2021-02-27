#pragma once

#include "QueryRenderer/Marks/BaseMark.h"

namespace QueryRenderer {

class LineMark : public BaseMark {
 public:
  LineMark(const JSONLocation& obj_loc, QueryRendererContext& ctx);
  ~LineMark() override;

  bool draw(const gfx::DeviceContext& device_ctx,
            const PerGpuData& mark_gpu_data,
            gfx::Framebuffer& framebuffer,
            const int accumulator_index) final;

  operator std::string() const final;

 private:
  ColorRenderProperty stroke_color_;
  RenderProperty<float> stroke_width_;
  RenderProperty<float> stroke_opacity_;
  EnumRenderProperty line_join_;
  RenderProperty<float> miter_limit_;

  BaseRenderPropertySet used_props_;
  BaseRenderPropertyConstSet used_props_const_;

  gfx::PipelineDescriptorUqPtr pipeline_descriptor_;

  void dataRefUpdateCB(RefEventType ref_event_type, const RefObjShPtr& ref_obj) final;
  bool doStroke();
  BaseRenderPropertyConstSet getUsedProps() const final;
  void initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                 const bool data_changed,
                                 const bool init) final;
  void buildShaders(ShaderBuilderVector& builders,
                    const BaseRenderPropertyConstSet& props,
                    const std::string& ssbo_name,
                    const std::string& ssbo_instance_name);

  void updateShader() final;
  void setUniformAttributes(PerGpuData& gpu_data) final;

  void buildPipelineDescriptors() final;
  void buildPipelines(PerGpuData& gpu_data) final;
  void buildStrokePrimitiveAssemblies(PerGpuData& gpu_data) final;

  void buildSubroutineBindings(ShaderBuilder& builder);

  void updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                        const std::set<GpuId>& used_gpus,
                                        const std::set<GpuId>& unused_gpus) final;

  static void buildPrimitiveAssemblyData(const GpuId& gpu_id,
                                         const BaseRenderPropertyConstSet& vbo_props,
                                         const QueryDataTableShPtr& data,
                                         gfx::Material& active_material,
                                         gfx::PrimitiveAssemblyAttrInfo& attr_info,
                                         const gfx::IndexBuffer*& ibo);
};

};  // namespace QueryRenderer
