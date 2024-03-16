#pragma once

#include <ostream>
#include <vector>

#include <rapidjson/document.h>
#include <rapidjson/pointer.h>

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Render/PPLLRender.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/VertexBufferRef.h"
#include "GfxDriver/ShaderCompiler/GlslStructBuilder.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "GfxDriver/Types.h"
#include "QueryRenderer/Data/QueryRowDataTable.h"
#include "QueryRenderer/Marks/BaseRenderProperty.h"
#include "QueryRenderer/Marks/Enums.h"
#include "QueryRenderer/PerGpuData.h"
#include "QueryRenderer/Types.h"
#include "Shared/EnumBitmaskOps.h"

namespace QueryRenderer {

class MarkProjectionShaderPolicy;
class RenderPropertyContainer;

class BaseMark {
 protected:
  class PerGpuData;

 public:
  BaseMark(GeomType geom_type,
           QueryRendererContext& ctx,
           const JSONLocation& obj_loc,
           DataOutputFormat data_output_format,
           bool must_use_data_ref);
  virtual ~BaseMark();

  GeomType getType() { return type_; }

  // NOTE: Mark PerGpuData is built lazily and is not guaranteed to exist for all gpus in
  // the vector
  std::vector<GpuId> getUsedGpus() const { return used_gpus_; }

  void propChangedCallback(BaseRenderProperty::ChangeType change_type) {
    using ct = BaseRenderProperty::ChangeType;
    switch (change_type) {
      case ct::kStructure:
        shader_dirty_ = true;
        break;
      case ct::kData:
        props_dirty_ = true;
        break;
      case ct::kValues:
        uniforms_dirty_ = true;
        break;
    }
  };

  void setShaderDirty() { shader_dirty_ = true; }
  void setPropsDirty() { props_dirty_ = true; }
  void setPipelinesDirty() { pipelines_dirty_ = true; }
  void setUniformsDirty() { uniforms_dirty_ = true; }

  bool isVisible() const { return is_visible_; }

  const QueryDataTableShPtr getDataPtr() const { return data_; }
  const std::unordered_set<QueryDataTableShPtr> getDataRefs() const;
  const std::unordered_set<ScaleShPtr> getScaleRefs() const;

  bool hasProjection() const;
  ProjectionShPtr getProjection() const;
  void setProjection(const std::string& projection_name, ProjectionShPtr projection);

  bool hasAccumulator() const;
  std::string getAccumulatorScaleName() const;
  ScaleShPtr getAccumulatorScale() const;

  virtual bool usesPerPixelLinkedLists() const { return false; }

  // set/clear accumulator should only be called by render property
  // TODO(croot): make these functions private and make render properties friends?
  void setAccumulatorScale(const ScaleShPtr& scale, const ScaleRefShPtr& scale_ref);
  void clearAccumulatorScale(const ScaleShPtr& scale);

  virtual bool draw(const gfx::DeviceContext& device_ctx,
                    const PerGpuData& mark_gpu_data,
                    gfx::Framebuffer& framebuffer,
                    const int accumulator_index) = 0;

  void setInvalidKey(const int64_t invalid_key) { invalid_key_ = invalid_key; }

  bool updateFromJSONObj(const JSONLocation& obj_loc);
  void update();

  struct CoordAttrInfo2d {
    const BaseRenderProperty* const x_prop;
    const BaseRenderProperty* const y_prop;

    CoordAttrInfo2d(const BaseRenderProperty* in_x_prop,
                    const BaseRenderProperty* in_y_prop)
        : x_prop{in_x_prop}, y_prop{in_y_prop} {}

    static OptionalStr constructOptFromPropCoord(const BaseRenderProperty& coord_prop);

    OptionalStr getXAttr() const;
    OptionalStr getYAttr() const;
  };
  virtual std::vector<CoordAttrInfo2d> getCoordPropAttrInfos() const;

  virtual operator std::string() const = 0;

  struct PropBufferState {
    BaseRenderPropertyConstSet vbo_props;
    BaseRenderPropertyConstSet ssbo_props;
    BaseRenderPropertyConstSet uniform_props;
    BaseRenderPropertyConstSet decimal_props;

    BaseRenderPropertyConstSet getAllUsedProps() const;
    void clear() {
      vbo_props.clear();
      ssbo_props.clear();
      uniform_props.clear();
      decimal_props.clear();
    }
  };

 protected:
  enum class CoordPackingTypeBits {
    kNone = 0,
    kCompressedGeo = 1 << 0,
    kPackedPixel = 1 << 1
  };

  using ValidateFunc = std::function<void(const std::string&, const JSONLocation&)>;
  using JSONParseCBFunc = std::function<void(const JSONLocation&)>;
  static JSONLocation initPropFromJSONObj(const QueryRendererContext* ctx,
                                          const QueryDataTableShPtr& data,
                                          const bool data_changed,
                                          const JSONLocation& prop_loc,
                                          BaseRenderProperty* prop,
                                          const rapidjson::Pointer& properties_json_path,
                                          ValidateFunc validate_type_func = nullptr,
                                          JSONParseCBFunc post_update_func = nullptr,
                                          JSONParseCBFunc post_data_update_func = nullptr,
                                          JSONParseCBFunc post_up_to_date_func = nullptr,
                                          JSONParseCBFunc post_empty_func = nullptr);

  static ValidateFunc validateNumPropFunc(BaseMark& mark);
  static ValidateFunc validateColorPropFunc(BaseMark& mark);
  static ValidateFunc validateEnumPropFunc(BaseMark& mark);
  static ValidateFunc validateBoolPropFunc(BaseMark& mark);

  GeomType type_;

  int64_t invalid_key_;

  QueryDataTableShPtr data_;

  struct ShaderCacheInfo {
    std::string tracking_string;
    gfx::ShaderCacheShPtrVector caches;
    ShaderCacheInfo(std::string tracking_string, gfx::ShaderCacheShPtrVector&& caches)
        : tracking_string(std::move(tracking_string)), caches(std::move(caches)) {}
    ShaderCacheInfo(ShaderCacheInfo&& other)
        : tracking_string(std::move(other.tracking_string))
        , caches(std::move(other.caches)) {}
    ShaderCacheInfo& operator=(const ShaderCacheInfo& other) = default;
  };

  std::vector<ShaderCacheInfo> fill_shader_caches_;
  std::vector<ShaderCacheInfo> stroke_shader_caches_;

  class PerGpuData : public BasePerGpuData {
   public:
    // Standard Mark components
    std::vector<gfx::MaterialUqPtr> fill_materials;
    std::vector<gfx::MaterialUqPtr> stroke_materials;
    std::vector<gfx::PrimitiveAssemblyUqPtr> fill_primitive_assemblies;
    std::vector<gfx::PrimitiveAssemblyUqPtr> stroke_primitive_assemblies;

    std::vector<gfx::resource_ptr<gfx::GraphicsPipeline>> graphics_pipelines;
    std::vector<gfx::resource_ptr<gfx::ComputePipeline>> compute_pipelines;

    // PPLL rendering
    std::unique_ptr<gfx::PPLLRender> ppll_render;

    // Legacy Symbols (geometry) only
    gfx::BufferWrapperUqPtr instanced_geom_vbo;
    gfx::BufferWrapperUqPtr instanced_geom_ibo;
    gfx::VertexBufferRefs vertex_buffer_refs_cache;

    explicit PerGpuData(RootPerGpuData& root_data) : BasePerGpuData{root_data} {}

    ~PerGpuData() override {
      if (instanced_geom_vbo) {
        getDeviceContext().getResourceManager().destroyBuffer(
            std::move(instanced_geom_vbo));
      }
      if (instanced_geom_ibo) {
        getDeviceContext().getResourceManager().destroyBuffer(
            std::move(instanced_geom_ibo));
      }
      destroyPipelines();
    }

    void destroyPipelines() {
      for (auto& pipeline : graphics_pipelines) {
        if (pipeline) {
          getDeviceContext().getResourceManager().destroyPipeline(std::move(pipeline));
        }
      }
      graphics_pipelines.clear();

      for (auto& pipeline : compute_pipelines) {
        if (pipeline) {
          getDeviceContext().getResourceManager().destroyPipeline(std::move(pipeline));
        }
      }
      compute_pipelines.clear();
    }
  };

  using PerGpuDataMap = std::map<GpuId, PerGpuData>;
  using ShaderBuilder = ::gfx::ShaderManager::Builder;
  using ShaderBuilderVector = ::gfx::ShaderManager::BuilderUqPtrVector;

  PerGpuDataMap per_gpu_data_;
  QueryRendererContext& ctx_;
  DataOutputFormat data_output_format_;

  rapidjson::Pointer data_ptr_json_path_;
  rapidjson::Pointer properties_json_path_;
  rapidjson::Pointer transform_ptr_json_path_;
  rapidjson::Pointer json_path_;

  // Gpus used by input data
  // Will not have valid PerGpuData until the Mark is visible and has been updated
  std::vector<GpuId> used_gpus_;

  // Pending PerGpuData additions
  std::vector<GpuId> pending_gpu_data_additions_;

  bool is_empty_;
  bool shader_dirty_;
  bool props_dirty_;
  bool pipelines_dirty_;
  bool uniforms_dirty_;

  PropBufferState prop_buf_loc_state_;

  // common mark properties
  std::unique_ptr<BaseRenderProperty::BaseMarkFacade> prop_mark_facade_;
  std::unique_ptr<RenderPropertyContainer> render_props_;
  void initIds(const bool data_changed);

  bool initFromJSONObj(const JSONLocation& obj_loc, bool must_use_data_ref);

  void initTransformsFromJSONObj(const JSONLocation& obj_loc,
                                 const std::vector<CoordAttrInfo2d>& coord_props);

  void initGpuResources();
  virtual CommonRenderPassTypeBits getRequiredCommonRenderPassTypes() const;

  virtual BaseRenderPropertyConstSet getUsedProps() const = 0;

  void updateProps(const BaseRenderPropertyConstSet& used_props);
  void insertFragShaderMain(ShaderBuilder& frag_builder);
  void setKeyInShaderBuilder(ShaderBuilder& builder);
  void setColorConvertSubroutines(ShaderBuilder& builder,
                                  const BaseRenderProperty* color_prop);
  // Insert type decl defines and type enum defines for RenderProperty in/out types
  void streamPropertyTypeInfoDefines(const BaseRenderPropertyConstSet& props,
                                     std::ostream& os) const;
  void streamUseUniformDefines(std::ostream& os) const;
  void streamPropertyGetters(
      const BaseRenderPropertyConstSet& props,
      std::ostream& os,
      MarkProjectionShaderPolicy* projection_policy = nullptr) const;

  void setProjectionUniformAttributes(gfx::Material& active_material);
  void bindIDPropUniformAttributes(gfx::Material& active_material);
  void bindKeyPropUniformAttributes(gfx::Material& active_material);

  std::string buildVertexShaderInputs() const;
  void addCommonRenderPropUniforms(gfx::GlslStructBuilder& ubo_struct_builder) const;

  void insertPropertyCodeInShaderBuilders(
      ShaderBuilderVector& builders,
      const BaseRenderPropertyConstSet& props,
      const MarkProjectionShaderPolicy& projection_policy,
      const std::string* ssbo_name = nullptr,
      const std::string* ssbo_instance_name = nullptr,
      const bool auto_inject_main = true);

  virtual void dataRefUpdateCB(RefEventType ref_event_type, const RefObjShPtr& ref_obj);

  bool needsMultisampleEnabled() const;
  gfx::RasterSampleCount getRasterizationSampleCount() const;
  void updateVisibility(const bool is_visible);

  // centralize these for now
  // @TODO(se/scb) improve this
  gfx::RenderPass& selectDrawRenderPass(
      const QueryRenderer::RootPerGpuData& root_gpu_data,
      const int accumulator_index) const;
  void doManualClear(const QueryRenderer::RootPerGpuData& root_gpu_data,
                     const int accumulator_index,
                     gfx::Framebuffer& framebuffer) const;

  void updateSlabAddressTableAndPropCompressionBitsUniforms(
      const PerGpuData& mark_gpu_data,
      const std::vector<std::string_view>& prop_names) const;

  // Wraps above automatically pulling all coord props from RenderPropertyContainer
  void updateSlabAddressTableAndPropCompressionBitsUniforms(
      const PerGpuData& mark_gpu_data) const;

 private:
  // Create new PerGpuData struct for gpus in pending_gpu_data_additions_
  void createPendingGpuData();
  virtual void initPPLLPerGpuData(PerGpuData& gpu_data) {}

  // Build Material, PrimitiveAssemblies, and Pipelines for gpus in
  // pending_gpu_data_additions_ using ShaderCaches from ShaderCacheInfo
  // Used to populate new gpus when the GLSL shader is still valid
  void buildResourcesOnNewGpus();

  void updatePrimitiveAssemblies(const std::shared_ptr<SqlQueryRowDataTableJSON>& data,
                                 const bool force_fill,
                                 const bool force_stroke);
  void updateUniformProperties();

  virtual void initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                         const bool data_changed,
                                         const bool init) = 0;

  virtual CoordPackingTypeBits getSupportedCoordPackingTypes() const {
    return CoordPackingTypeBits::kNone;
  }

  // Build GLSL shaders, generate ShaderCaches and Materials, and dirty props
  // so that dependent resources are built / updated
  virtual void updateShader() = 0;

  // Build Material resources in the fill or stroke slot
  void buildMaterials(const MarkGpuResourceSlot slot,
                      const std::string& resource_tracking_string,
                      gfx::ShaderCacheShPtrVector& caches,
                      const std::vector<GpuId>& gpus);

  virtual void setUniformAttributes(PerGpuData& gpu_data) = 0;

  virtual void updatePipelines();

  virtual void buildPipelineDescriptors() = 0;
  virtual void buildPipelines(PerGpuData& gpu_data) = 0;
  virtual void buildFillPrimitiveAssemblies(PerGpuData& gpu_data);
  virtual void buildStrokePrimitiveAssemblies(PerGpuData& gpu_data);

  virtual void updateRenderPropertyGpuResources(
      const std::vector<GpuId>& add_gpus,
      const std::vector<GpuId>& remove_gpus) = 0;

  void unsubscribeFromProjectionEvent();
  void subscribeToProjectionEvent(const ProjectionShPtr& projection);
  void projectionRefUpdateCB(RefEventType ref_event_type, const RefObjShPtr& ref_obj);
  void updateProjectionPtr(ProjectionShPtr projection);

  void clearProjection();
  void clearTransforms();

  void updateDataPtr(QueryDataTableShPtr& data);
  void unsubscribeFromDataEvent();
  void subscribeToDataEvent();

  bool hasPackedPixelCoordDataColumn(std::string& name) const;

  bool is_visible_;
  ScaleWkPtr active_accumulator_;
  ProjectionWkPtr active_projection_;
  RefCallbackId projection_ref_subscription_id_ = 0;
  RefCallbackId data_ref_subscription_id_ = 0;

  friend class QueryRendererContext;
};

}  // namespace QueryRenderer

ENABLE_BITMASK_OPS(QueryRenderer::BaseMark::CoordPackingTypeBits);
