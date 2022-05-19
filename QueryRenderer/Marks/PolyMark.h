#pragma once

#include "QueryRenderer/Marks/BaseMark.h"

#include "QueryRenderer/Marks/RenderProperty.h"

namespace QueryRenderer {

class PolyMark : public BaseMark {
 public:
  PolyMark(const JSONLocation& obj_loc, QueryRendererContext& ctx);
  ~PolyMark() override;

  bool usesPerPixelLinkedLists() const final { return true; }

  bool draw(const gfx::DeviceContext& device_ctx,
            const PerGpuData& mark_gpu_data,
            gfx::Framebuffer& framebuffer,
            const int accumulator_index) final;

  operator std::string() const final;

 private:
  ColorRenderProperty fill_color_;
  RenderProperty<float> fill_opacity_;
  ColorRenderProperty stroke_color_;
  RenderProperty<float> stroke_width_;
  RenderProperty<float> stroke_opacity_;
  EnumRenderProperty line_join_;
  RenderProperty<float> miter_limit_;

  BaseRenderPropertySet used_fill_props_;
  BaseRenderPropertySet used_stroke_props_;
  BaseRenderPropertyConstSet used_fill_props_const_;
  BaseRenderPropertyConstSet used_stroke_props_const_;

  bool use_ppll_for_fill_;

  enum DrawStage { kStencil, kCover, kOutlineLegacy, kNumLegacyStages };
  enum PPLLStage {
    kCountFragments,
    kCaptureFragments,
    kCompositeFragments,
    kOutlinePPLL,
    kNumPPLLStages
  };

  enum PPLLSpecialization { kDefaultComposite, kOverflowComposite };

  static const uint32_t kTileIndexPushConstantOffset{4};
  static std::vector<gfx::PushConstantRange> capture_and_comp_push_constants;
  int outline_pipeline_index_;
  gfx::PipelineDescriptorUqPtr pipeline_descriptors_[4];

  void dataRefUpdateCB(RefEventType ref_event_type, const RefObjShPtr& ref_obj) final;
  bool doFill();
  bool doStroke();
  BaseRenderPropertyConstSet getUsedProps() const final;
  void initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                 const bool data_changed,
                                 const bool init) final;

  void buildShaders(ShaderBuilderVector& builders,
                    const BaseRenderPropertyConstSet& props,
                    const std::string& ssbo_name,
                    const std::string& ssbo_instance_name,
                    const bool auto_inject_main);

  void updateShader() final;
  void setUniformAttributes(PerGpuData& gpu_data) final;

  void buildPipelineDescriptors() final;
  void buildPipelines(PerGpuData& gpu_data) final;
  void buildFillPrimitiveAssemblies(PerGpuData& gpu_data) final;
  void buildStrokePrimitiveAssemblies(PerGpuData& gpu_data) final;

  // Only the vertex shader uses subroutines
  void buildSubroutineBindings(ShaderBuilder& builder,
                               const BaseRenderPropertyConstSet& props);

  void setUniformAttributes(gfx::Material& active_material,
                            const BaseRenderPropertyConstSet& props,
                            const bool is_stencil_pass,
                            const bool requires_projection);

  void updateRenderPropertyGpuResources(const std::vector<GpuId>& add_gpus,
                                        const std::vector<GpuId>& remove_gpus) final;

  CommonRenderPassTypeBits getRequiredCommonRenderPassTypes() const final;

  void drawFillPPLL(const gfx::DeviceContext& device_ctx,
                    PerGpuData& mark_gpu_data,
                    gfx::Framebuffer& framebuffer,
                    const int accumulator_index);

  void drawFillStencilThenCover(const gfx::DeviceContext& device_ctx,
                                PerGpuData& mark_gpu_data,
                                gfx::Framebuffer& framebuffer,
                                const int accumulator_index);

  static void buildAttrMap(const GpuId& gpu_id,
                           const BaseRenderPropertyConstSet& vbo_props,
                           gfx::Material& active_material,
                           gfx::PrimitiveAssemblyAttrInfo& attr_info);
};

}  // namespace QueryRenderer
