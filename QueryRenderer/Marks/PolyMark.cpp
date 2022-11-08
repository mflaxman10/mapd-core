#include "QueryRenderer/Marks/PolyMark.h"

#include <algorithm>
#include <regex>
#include <vector>

#include "GfxDriver/Commands/CommandList.h"
#include "GfxDriver/Objects/TileBuilder.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/Pipeline.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Render/PPLLConstants.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/Resources/Texture.h"
#include "GfxDriver/Resources/UniformBuffer.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Data/QueryPolyDataTable.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/Marks/MarkProjectionShaderPolicy.h"
#include "QueryRenderer/Marks/RenderPropertyContainer.h"
#include "QueryRenderer/Marks/Utils.h"
#include "QueryRenderer/Projections/Projection.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Utils/ProfUtils.h"
#include "Shared/scope.h"

#include "Shared/measure.h"

#define DEFAULT_MAX_UNIQUE_IDS 64u

namespace QueryRenderer {

using ::gfx::ShaderBlockLayout;
using ::gfx::ShaderStage;
using ::gfx::ShaderStageBits;
using ShaderBuilder = ::gfx::ShaderManager::Builder;

namespace {
inline std::string getFillBlockName() {
  return "PolyData";
}

inline std::string getStrokeBlockName() {
  return "LineData";
}
}  // namespace

PolyMark::PolyMark(const JSONLocation& obj_loc, QueryRendererContext& ctx)
    : BaseMark(GeomType::kPolys, ctx, obj_loc, DataOutputFormat::kPolys, true)
    , use_ppll_for_fill_{ctx.getGlobalContext().usePPLLPolyRendering()}
    , outline_pipeline_index_{use_ppll_for_fill_ ? static_cast<int>(kOutlinePPLLPipeline)
                                                 : static_cast<int>(kOutlineLegacy)} {
  using type = RenderPropertyCreateInfo::Type;
  using flag = RenderPropertyFlagBits;
  std::vector<RenderPropertyCreateInfo> render_property_ci{
      {type::kFillColor, flag::kUseScale, false, gfx::ColorUnion(0.f, 0.f, 0.f, 1.f)},
      {type::kFillOpacity, flag::kUseScale, false, 1.0f},
      {type::kStrokeColor, flag::kUseScale, false, gfx::ColorUnion(1.f, 1.f, 1.f, 1.f)},
      {type::kStrokeOpacity, flag::kUnspecified, false, 1.0f},
      {type::kStrokeWidth, flag::kUnspecified, false, 0.0f},
      {type::kLineJoinType,
       flag::kFlexibleType,
       false,
       static_cast<int>(LineJoinType::kMiter),
       QueryDataType::LINE_JOIN_ENUM,
       convertStringToLineJoinEnum},
      {type::kMiterLimit, flag::kFlexibleType, false, 10.0f}};  // scb: unused?

  render_props_ = std::make_unique<RenderPropertyContainer>(
      ctx, *prop_mark_facade_, std::move(render_property_ci));

  used_fill_props_ = {render_props_->x.get(),
                      render_props_->y.get(),
                      render_props_->opacity.get(),
                      render_props_->fill_color.get(),
                      render_props_->fill_opacity.get()},
  used_stroke_props_ = {render_props_->x.get(),
                        render_props_->y.get(),
                        render_props_->opacity.get(),
                        render_props_->stroke_color.get(),
                        render_props_->stroke_opacity.get(),
                        render_props_->stroke_width.get(),
                        render_props_->line_join_type.get(),
                        render_props_->miter_limit.get()};

  used_fill_props_const_.insert(used_fill_props_.begin(), used_fill_props_.end());
  used_stroke_props_const_.insert(used_stroke_props_.begin(), used_stroke_props_.end());
  initPropertiesFromJSONObj(obj_loc, true, true);
  initTransformsFromJSONObj(obj_loc, getCoordProps());
  json_path_ = obj_loc.getPathRef();
}

PolyMark::~PolyMark() {}

BaseRenderPropertyConstSet PolyMark::getUsedProps() const {
  BaseRenderPropertyConstSet rtn(used_fill_props_const_);
  rtn.insert(used_stroke_props_const_.begin(), used_stroke_props_const_.end());
  return rtn;
}

void PolyMark::initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                         const bool data_changed,
                                         const bool init) {
  RENDER_LOG_SCOPE() << " data_changed: " << data_changed << "  init: " << init;
  const auto prop_loc = obj_loc.getMember(JSONSchema_v1::Marks::kPropertiesProp);
  RUNTIME_EX_ASSERT(
      prop_loc.isValid(),
      RapidJSONUtils::createJsonParseError(
          obj_loc,
          "Poly mark objects must have a \"" +
              std::string(JSONSchema_v1::Marks::kPropertiesProp) + "\" property."));

  auto prev_path = properties_json_path_;
  properties_json_path_ = obj_loc.getPathRef();
  if (!ctx_.isJSONCacheUpToDate(prev_path, prop_loc) || data_changed || init) {
    RUNTIME_EX_ASSERT(prop_loc.isObject(),
                      RapidJSONUtils::createJsonParseError(
                          prop_loc, "Property must be a json object."));

    render_props_->initFromJSONObj(obj_loc, data_changed);

    initIds(data_changed);

    if (init || data_changed) {
      updateProps(getUsedProps());
    }

    updateVisibility(render_props_->isFillActive() || render_props_->isStrokeActive());
  }
}

void PolyMark::initPPLLPerGpuData(PerGpuData& gpu_data) {
  if (use_ppll_for_fill_) {
    gpu_data.ppll_render =
        std::make_unique<gfx::PPLLRender>(gpu_data.getDeviceContext(),
                                          gpu_data.getRootPerGpuData().getPPLLResources(),
                                          true,
                                          true,
                                          true,
                                          DEFAULT_MAX_UNIQUE_IDS);
  }
}

void PolyMark::buildShaders(ShaderBuilderVector& builders,
                            const BaseRenderPropertyConstSet& props,
                            const std::string& ssbo_name,
                            const std::string& ssbo_instance_name,
                            const bool auto_inject_main) {
  // TODO(croot): support per vertex colors?
  bool use_per_vert_color = false;
  for (auto& builder : builders) {
    builder->replaceFirstTag("usePerVertColor", std::to_string(use_per_vert_color));
  }

  // TODO(scb): support per vertex opacity?
  bool use_per_vert_opacity = false;
  for (auto& builder : builders) {
    builder->replaceFirstTag("usePerVertOpacity", std::to_string(use_per_vert_opacity));
  }

  // TODO(scb): support per vertex fill opacity?
  bool use_per_vert_fill_opacity = false;
  for (auto& builder : builders) {
    builder->replaceFirstTag("usePerVertFillOpacity",
                             std::to_string(use_per_vert_fill_opacity));
  }

  // TODO(croot): support per vertex widths?
  bool use_per_vert_width = false;
  for (auto& builder : builders) {
    builder->replaceFirstTag("usePerVertWidth", std::to_string(use_per_vert_width));
  }

  // TODO(scb): support per vertex stroke opacity?
  bool use_per_vert_stroke_opacity = false;
  for (auto& builder : builders) {
    builder->replaceFirstTag("usePerVertStrokeOpacity",
                             std::to_string(use_per_vert_stroke_opacity));
  }

  bool use_per_vert_id = false;
  for (auto& builder : builders) {
    builder->replaceFirstTag("usePerVertId", std::to_string(use_per_vert_id));
  }

  // Inject remaining code (prop types, scales, projections, casting, etc.)
  auto* ssbo_name_p = ssbo_name.size() ? &ssbo_name : nullptr;
  auto* ssbo_instance_name_p = ssbo_instance_name.size() ? &ssbo_instance_name : nullptr;
  BaseMark::insertPropertyCodeInShaderBuilders(
      builders,
      props,
      MarkProjectionShaderPolicy({render_props_->x.get(), render_props_->y.get()}),
      ssbo_name_p,
      ssbo_instance_name_p,
      auto_inject_main);
}

void PolyMark::dataRefUpdateCB(RefEventType ref_event_type, const RefObjShPtr& ref_obj) {
  if (!shader_dirty_ && per_gpu_data_.size() &&
      (ref_event_type == RefEventType::kUpdate ||
       ref_event_type == RefEventType::kReplace)) {
    auto data = std::dynamic_pointer_cast<SqlQueryPolyDataTableJSON>(ref_obj);
    if (data) {
      if (data->hasLayoutChanged(QDTLayoutChangedFlags::kSsboContents)) {
        setShaderDirty();
      }
      if (data->hasQueryTypeChanged()) {
        setPropsDirty();
      }
    }
  }
}

void PolyMark::updateShader() {
  RENDER_LOG_SCOPE() << "building glsl shaders";
  ctx_.clearMarkShaders(*this);

  bool do_fill = render_props_->isFillActive();
  auto& shader_mgr = ctx_.getShaderManager();
  if (do_fill) {
    // PPLL path
    if (use_ppll_for_fill_) {
      auto fragment_count_builders = shader_mgr.createBuilderVector(
          {{"Marks/ppllPolyTemplate_count.vert"}, {"Marks/ppllCountFragments.frag"}});

      auto fragment_capture_builders =
          shader_mgr.createBuilderVector({{"Marks/ppllPolyTemplate_capture.vert"},
                                          {"Marks/ppllPolyTemplate_capture.frag"}});

      fragment_capture_builders[1]->setExternalUniformBuffers({"IMAGE_TILES_UBO"});
      auto num_samples_str = std::to_string(ctx_.getGlobalContext().getNumSamples());
      auto num_tiles_str = std::to_string(gfx::kNumPPLLTiles);
      auto tile_offset_str = std::to_string(kTileIndexPushConstantOffset);

      fragment_capture_builders[1]->replaceFirstTag("numSamples", num_samples_str);
      fragment_capture_builders[1]->replaceFirstTag("numTiles", num_tiles_str);
      fragment_capture_builders[1]->replaceFirstTag("tileIndexOffset", tile_offset_str);

      auto fragment_composite_builders =
          shader_mgr.createBuilderVector({{"Marks/ppllPolyTemplate_composite.comp"}});

      fragment_composite_builders[0]->setExternalUniformBuffers(
          {"IMAGE_DATA_UBO", "IMAGE_TILES_UBO"});
      fragment_composite_builders[0]->replaceFirstTag("numSamples", num_samples_str);
      fragment_composite_builders[0]->replaceFirstTag(
          "defaultMaxUniqueIds", std::to_string(DEFAULT_MAX_UNIQUE_IDS));
      fragment_composite_builders[0]->replaceFirstTag("numTiles", num_tiles_str);
      fragment_composite_builders[0]->replaceFirstTag("tileIndexOffset", tile_offset_str);
      fragment_composite_builders[0]->replaceAllTags(
          "workgroupSize",
          std::to_string(
              ctx_.getGlobalContext().getGfxContext().getDeviceLimits().subgroup_size));

      buildShaders(fragment_count_builders,
                   used_fill_props_const_,
                   getFillBlockName(),
                   "polyData",
                   false);
      buildShaders(fragment_capture_builders,
                   used_fill_props_const_,
                   getFillBlockName(),
                   "polyData",
                   false);
      buildShaders(fragment_composite_builders,
                   used_fill_props_const_,
                   getFillBlockName(),
                   "polyData",
                   false);

      buildSubroutineBindings(*fragment_capture_builders[0], used_fill_props_const_);
      buildSubroutineBindings(*fragment_composite_builders[0], used_fill_props_const_);
      BaseMark::setColorConvertSubroutines(*fragment_composite_builders[0],
                                           render_props_->fill_color.get());

      ctx_.buildMarkShaders(*this,
                            MarkGpuResourceSlot::kFill,
                            "PolyMark Count Fragments",
                            std::move(fragment_count_builders));
      ctx_.buildMarkShaders(*this,
                            MarkGpuResourceSlot::kFill,
                            "PolyMark Capture Fragments",
                            std::move(fragment_capture_builders));
      ctx_.buildMarkShaders(*this,
                            MarkGpuResourceSlot::kFill,
                            "PolyMark Composite Fragments",
                            std::move(fragment_composite_builders));
    } else {
      // Stencil / Cover path
      auto poly_stencil_builders =
          shader_mgr.createBuilderVector({{"Marks/polyTemplate_stencil.vert"}});

      auto poly_cover_builders = shader_mgr.createBuilderVector(
          {{"Marks/polyTemplate_cover.vert"}, {"Marks/polyTemplate_cover.frag"}});

      buildShaders(poly_stencil_builders,
                   used_fill_props_const_,
                   getFillBlockName(),
                   "polyData",
                   true);
      buildShaders(poly_cover_builders,
                   used_fill_props_const_,
                   getFillBlockName(),
                   "polyData",
                   true);

      // only cover shaders have these
      buildSubroutineBindings(*poly_cover_builders[0], used_fill_props_const_);
      buildSubroutineBindings(*poly_cover_builders[1], used_fill_props_const_);
      BaseMark::setColorConvertSubroutines(*poly_cover_builders[0],
                                           render_props_->fill_color.get());

      ctx_.buildMarkShaders(*this,
                            MarkGpuResourceSlot::kFill,
                            "PolyMark Stencil",
                            std::move(poly_stencil_builders));
      ctx_.buildMarkShaders(*this,
                            MarkGpuResourceSlot::kFill,
                            "PolyMark Fill",
                            std::move(poly_cover_builders));
    }
  }

  if (render_props_->isStrokeActive()) {
    auto line_builders = shader_mgr.createBuilderVector({{"Marks/lineTemplate.vert"},
                                                         {"Marks/lineTemplate.frag"},
                                                         {"Marks/lineTemplate.geom"}});

    buildShaders(
        line_builders, used_stroke_props_const_, getStrokeBlockName(), "lineData", true);
    line_builders[2]->replaceFirstTag("doStrokeAccum", std::to_string(false));

    buildSubroutineBindings(*line_builders[0], used_stroke_props_const_);
    buildSubroutineBindings(*line_builders[1], used_stroke_props_const_);
    BaseMark::setColorConvertSubroutines(*line_builders[0],
                                         render_props_->stroke_color.get());

    ctx_.buildMarkShaders(
        *this, MarkGpuResourceSlot::kStroke, "PolyMark Stroke", std::move(line_builders));
  }

  shader_dirty_ = false;

  // set the props dirty to force a rebind with the new shader
  setPropsDirty();
}

gfx::PushConstantRanges PolyMark::capture_and_comp_push_constants = {
    // batch offset push constant, offset = 0, size = 4
    gfx::PushConstantRange(gfx::ShaderStageBits::kVertex, 0u, sizeof(uint32_t)),
    // tile index push constant, offset = 4, size = 4
    gfx::PushConstantRange(
        gfx::ShaderStageBits::kFragment | gfx::ShaderStageBits::kCompute,
        kTileIndexPushConstantOffset,
        sizeof(uint32_t))};

void PolyMark::buildPipelineDescriptors() {
  // PPLL path
  if (use_ppll_for_fill_) {
    if (!pipeline_descriptors_[kCountFragmentsPipeline]) {
      CHECK(!pipeline_descriptors_[kCaptureFragmentsPipeline]);
      CHECK(!pipeline_descriptors_[kOutlinePPLLPipeline]);
      pipeline_descriptors_[kCountFragmentsPipeline] =
          std::make_unique<gfx::PipelineDescriptor>();
      pipeline_descriptors_[kCaptureFragmentsPipeline] =
          std::make_unique<gfx::PipelineDescriptor>();
      pipeline_descriptors_[kCaptureFragmentsPipeline]->setPushConstantRanges(
          capture_and_comp_push_constants);
      pipeline_descriptors_[kOutlinePPLLPipeline] =
          std::make_unique<gfx::PipelineDescriptor>();
      CHECK(pipeline_descriptors_[kCountFragmentsPipeline]);
      CHECK(pipeline_descriptors_[kCaptureFragmentsPipeline]);
      CHECK(pipeline_descriptors_[kOutlinePPLLPipeline]);
    }

    pipeline_descriptors_[kCountFragmentsPipeline]->setEnableMultisample(
        needsMultisampleEnabled());

    pipeline_descriptors_[kCaptureFragmentsPipeline]->setEnableMultisample(
        needsMultisampleEnabled());
  } else {
    if (!pipeline_descriptors_[kStencil]) {
      CHECK(!pipeline_descriptors_[kCover]);
      CHECK(!pipeline_descriptors_[kOutlineLegacy]);
      pipeline_descriptors_[kStencil] = std::make_unique<gfx::PipelineDescriptor>();
      pipeline_descriptors_[kCover] = std::make_unique<gfx::PipelineDescriptor>();
      pipeline_descriptors_[kOutlineLegacy] = std::make_unique<gfx::PipelineDescriptor>();
      CHECK(pipeline_descriptors_[kStencil]);
      CHECK(pipeline_descriptors_[kCover]);
      CHECK(pipeline_descriptors_[kOutlineLegacy]);
    }

    //
    // stencil
    //

    pipeline_descriptors_[kStencil]->setEnableMultisample(needsMultisampleEnabled());
    pipeline_descriptors_[kStencil]->setEnableStencilTest(true);
    pipeline_descriptors_[kStencil]->setEnableDepthTest(false);
    pipeline_descriptors_[kStencil]->setStencilFunc(gfx::StencilFunc::kAlways, 1, 1);
    pipeline_descriptors_[kStencil]->setStencilOp(
        gfx::StencilOp::kInvert, gfx::StencilOp::kInvert, gfx::StencilOp::kInvert);
    pipeline_descriptors_[kStencil]->setEnableColorWrites(false);

    //
    // cover
    //

    pipeline_descriptors_[kCover]->setSubpassIndex(1);
    pipeline_descriptors_[kCover]->setEnableMultisample(needsMultisampleEnabled());
    pipeline_descriptors_[kCover]->setEnableStencilTest(true);
    pipeline_descriptors_[kCover]->setEnableDepthTest(true);
    pipeline_descriptors_[kCover]->setStencilFunc(gfx::StencilFunc::kEqual, 1, 1);
    pipeline_descriptors_[kCover]->setStencilOp(
        gfx::StencilOp::kZero, gfx::StencilOp::kZero, gfx::StencilOp::kZero);
    pipeline_descriptors_[kCover]->setEnableColorWrites(true);
    pipeline_descriptors_[kCover]->getPushConstantRanges().clear();
    if (prop_buf_loc_state_.ssbo_props.size()) {
      // Add push constant for ssbo index
      pipeline_descriptors_[kCover]->getPushConstantRanges().insert(
          ShaderStageBits::kVertex, 0, sizeof(uint32_t));
    }
  }

  //
  // outline
  //
  pipeline_descriptors_[outline_pipeline_index_]->setEnableMultisample(
      needsMultisampleEnabled());
  pipeline_descriptors_[outline_pipeline_index_]->setEnableDepthTest(true);
  pipeline_descriptors_[outline_pipeline_index_]->getPushConstantRanges().clear();
  pipeline_descriptors_[outline_pipeline_index_]->getPushConstantRanges().insert(
      ShaderStageBits::kVertex, 0, sizeof(uint32_t));
}

void PolyMark::buildPipelines(PerGpuData& per_gpu_data) {
  per_gpu_data.destroyPipelines();
  // reset the cached overflow specialization size
  per_gpu_data.graphics_pipelines.resize(use_ppll_for_fill_
                                             ? static_cast<int>(kNumPPLLGraphicsPipelines)
                                             : static_cast<int>(kNumLegacyStages));
  per_gpu_data.compute_pipelines.resize(
      use_ppll_for_fill_ ? static_cast<int>(kNumPPLLComputePipelines) : 0);
  auto& resource_mgr = per_gpu_data.getResourceManager();
  auto& root_gpu_data = per_gpu_data.getRootPerGpuData();
  bool is_multisample_enabled = needsMultisampleEnabled();

  if (per_gpu_data.fill_primitive_assemblies.size() &&
      per_gpu_data.fill_primitive_assemblies[0]) {
    CHECK(per_gpu_data.fill_materials.size() && per_gpu_data.fill_materials[0]);

    if (use_ppll_for_fill_) {
      // PPLL path
      CHECK(per_gpu_data.ppll_render);
      auto& empty_render_pass = root_gpu_data.getEmptyRenderPass();

      per_gpu_data.graphics_pipelines[kCountFragmentsPipeline] =
          resource_mgr.createGraphicsPipeline(
              "PolyMark Count Fragments",
              *per_gpu_data.fill_materials[kCountFragmentsMaterial],
              *pipeline_descriptors_[kCountFragmentsPipeline],
              per_gpu_data.fill_primitive_assemblies[kCountFragmentsPipeline].get());
      per_gpu_data.graphics_pipelines[kCountFragmentsPipeline]->create(empty_render_pass);

      per_gpu_data.graphics_pipelines[kCaptureFragmentsPipeline] =
          resource_mgr.createGraphicsPipeline(
              "PolyMark Capture Fragments",
              *per_gpu_data.fill_materials[kCaptureFragmentsMaterial],
              *pipeline_descriptors_[kCaptureFragmentsPipeline],
              per_gpu_data.fill_primitive_assemblies[kCaptureFragmentsPipeline].get());
      per_gpu_data.graphics_pipelines[kCaptureFragmentsPipeline]->create(
          empty_render_pass);

      static std::vector<gfx::SpecializationMapEntry> spec_map = {
          {0, 0, sizeof(uint32_t)}};
      per_gpu_data.compute_pipelines[kCompositeFragmentsPipeline] =
          resource_mgr.createComputePipeline(
              "PolyMark Composite Fragments",
              *per_gpu_data.fill_materials[kCompositeFragmentsMaterial],
              spec_map,
              capture_and_comp_push_constants);
      // create default specialization (DEFAULT_MAX_UNIQUE_IDS)
      per_gpu_data.compute_pipelines[kCompositeFragmentsPipeline]->create();

      per_gpu_data.ppll_render->setPipelineResources(
          {per_gpu_data.fill_materials[kCountFragmentsMaterial].get(),
           per_gpu_data.graphics_pipelines[kCountFragmentsPipeline].get()},
          {per_gpu_data.fill_materials[kCaptureFragmentsMaterial].get(),
           per_gpu_data.graphics_pipelines[kCaptureFragmentsPipeline].get()},
          {per_gpu_data.fill_materials[kCompositeFragmentsMaterial].get(),
           per_gpu_data.compute_pipelines[kCompositeFragmentsPipeline].get()});
    } else {
      // Legacy path

      // stencil
      per_gpu_data.graphics_pipelines[kStencil] = resource_mgr.createGraphicsPipeline(
          "PolyMark Stencil",
          *per_gpu_data.fill_materials[kStencil],
          *pipeline_descriptors_[kStencil],
          per_gpu_data.fill_primitive_assemblies[kStencil].get());
      per_gpu_data.graphics_pipelines[kStencil]->create(root_gpu_data.getCommonRenderPass(
          CommonRenderPassType::kDepthStencilThenAll, is_multisample_enabled));

      // cover
      per_gpu_data.graphics_pipelines[kCover] = resource_mgr.createGraphicsPipeline(
          "PolyMark Cover",
          *per_gpu_data.fill_materials[kCover],
          *pipeline_descriptors_[kCover],
          per_gpu_data.fill_primitive_assemblies[kCover].get());
      per_gpu_data.graphics_pipelines[kCover]->create(
          per_gpu_data.getRootPerGpuData().getCommonRenderPass(
              CommonRenderPassType::kDepthStencilThenAll, is_multisample_enabled));
    }
  }

  if (per_gpu_data.stroke_primitive_assemblies.size() &&
      per_gpu_data.stroke_primitive_assemblies[0]) {
    CHECK(per_gpu_data.stroke_materials.size() && per_gpu_data.stroke_materials[0]);

    // outline
    per_gpu_data.graphics_pipelines[outline_pipeline_index_] =
        resource_mgr.createGraphicsPipeline(
            "PolyMark Outline",
            *per_gpu_data.stroke_materials[0],
            *pipeline_descriptors_[outline_pipeline_index_],
            per_gpu_data.stroke_primitive_assemblies[0].get());
    per_gpu_data.graphics_pipelines[outline_pipeline_index_]->create(
        per_gpu_data.getRootPerGpuData().getCommonRenderPass(
            CommonRenderPassType::kAllAttachments, is_multisample_enabled));
  }
}

void PolyMark::buildSubroutineBindings(ShaderBuilder& builder,
                                       const BaseRenderPropertyConstSet& props) {
  for (auto const* prop : prop_buf_loc_state_.vbo_props) {
    if (props.find(prop) != props.end()) {
      const auto& scale_ref = prop->getScaleReference();
      if (scale_ref != nullptr) {
        scale_ref->buildSubroutineBindings(builder, "_" + prop->getName());
      }
    }
  }

  for (auto const* prop : prop_buf_loc_state_.ssbo_props) {
    if (props.find(prop) != props.end()) {
      const auto& scale_ref = prop->getScaleReference();
      if (scale_ref != nullptr) {
        scale_ref->buildSubroutineBindings(builder, "_" + prop->getName());
      }
    }
  }

  for (auto const* prop : prop_buf_loc_state_.uniform_props) {
    if (props.find(prop) != props.end()) {
      const auto& scale_ref = prop->getScaleReference();
      if (scale_ref != nullptr) {
        scale_ref->buildSubroutineBindings(builder, "_" + prop->getName());
      }
    }
  }
}

void PolyMark::buildAttrMap(const GpuId& gpu_id,
                            const BaseRenderPropertyConstSet& vbo_props,
                            gfx::Material& active_material,
                            gfx::PrimitiveAssemblyAttrInfo& attr_info) {
  int attr_count = 0;
  int vbo_size = 0;
  int prop_size = 0;
  for (auto const* prop : vbo_props) {
    if (!active_material.hasVertexAttribute(prop->getName())) {
      continue;
    }
    attr_count++;
    prop_size = prop->size(gpu_id);
    if (attr_count == 1) {
      vbo_size = prop_size;
    } else {
      RUNTIME_EX_ASSERT(prop_size == vbo_size,
                        "Invalid poly mark. The sizes of the vertex buffer attributes do "
                        "not match for gpuId " +
                            std::to_string(gpu_id) + ". " + std::to_string(vbo_size) +
                            "!=" + std::to_string(prop_size));
    }
    prop->addToPrimitiveAssemblyAttrInfo(gpu_id, attr_info);
  }
}

void PolyMark::buildFillPrimitiveAssemblies(PerGpuData& gpu_data) {
  CHECK(!gpu_data.fill_materials.empty());
  gpu_data.fill_primitive_assemblies.clear();
  auto gpu_id = gpu_data.getGpuId();
  auto& resource_mgr = gpu_data.getResourceManager();

  if (use_ppll_for_fill_) {
    // PPLL path
    gfx::PrimitiveAssemblyAttrInfo attr_info_count_fragments, attr_info_capture_fragments;
    buildAttrMap(gpu_id,
                 prop_buf_loc_state_.vbo_props,
                 *gpu_data.fill_materials[kCountFragmentsMaterial],
                 attr_info_count_fragments);
    buildAttrMap(gpu_id,
                 prop_buf_loc_state_.vbo_props,
                 *gpu_data.fill_materials[kCaptureFragmentsMaterial],
                 attr_info_capture_fragments);
    gpu_data.fill_primitive_assemblies.push_back(resource_mgr.createPrimitiveAssembly(
        "PolyMark (Fill, Count)",
        gfx::PrimitiveTopology::kTriangleFan,
        *gpu_data.fill_materials[kCountFragmentsMaterial],
        attr_info_count_fragments,
        nullptr));
    gpu_data.fill_primitive_assemblies.push_back(resource_mgr.createPrimitiveAssembly(
        "PolyMark (Fill, Capture)",
        gfx::PrimitiveTopology::kTriangleFan,
        *gpu_data.fill_materials[kCaptureFragmentsMaterial],
        attr_info_capture_fragments,
        nullptr));
  } else {
    // Stencil / cover path
    gfx::PrimitiveAssemblyAttrInfo attr_info_stencil, attr_info_cover;
    buildAttrMap(gpu_id,
                 prop_buf_loc_state_.vbo_props,
                 *gpu_data.fill_materials[kStencil],
                 attr_info_stencil);
    buildAttrMap(gpu_id,
                 prop_buf_loc_state_.vbo_props,
                 *gpu_data.fill_materials[kCover],
                 attr_info_cover);
    gpu_data.fill_primitive_assemblies.push_back(
        resource_mgr.createPrimitiveAssembly("PolyMark (Fill, Stencil)",
                                             gfx::PrimitiveTopology::kTriangleFan,
                                             *gpu_data.fill_materials[kStencil],
                                             attr_info_stencil,
                                             nullptr));
    gpu_data.fill_primitive_assemblies.push_back(
        resource_mgr.createPrimitiveAssembly("PolyMark (Fill, Cover)",
                                             gfx::PrimitiveTopology::kTriangleFan,
                                             *gpu_data.fill_materials[kCover],
                                             attr_info_cover,
                                             nullptr));
  }
}

void PolyMark::buildStrokePrimitiveAssemblies(PerGpuData& gpu_data) {
  CHECK(!gpu_data.stroke_materials.empty());
  gfx::PrimitiveAssemblyAttrInfo attr_info_stroke;
  buildAttrMap(gpu_data.getGpuId(),
               prop_buf_loc_state_.vbo_props,
               *gpu_data.stroke_materials[0],
               attr_info_stroke);
  gpu_data.stroke_primitive_assemblies.clear();
  gpu_data.stroke_primitive_assemblies.push_back(
      gpu_data.getResourceManager().createPrimitiveAssembly(
          "PolyMark (Stroke)",
          gfx::PrimitiveTopology::kLineStripAdjacency,
          *gpu_data.stroke_materials[0],
          attr_info_stroke,
          nullptr));
}

void PolyMark::setUniformAttributes(PerGpuData& gpu_data) {
  RENDER_LOG_SCOPE();
  auto gpu_id = gpu_data.getGpuId();
  CHECK(data_);
  auto poly_table = std::dynamic_pointer_cast<BaseQueryPolyDataTable>(data_);
  CHECK(poly_table);
  if (!gpu_data.fill_materials.empty()) {
    if (use_ppll_for_fill_) {
      //
      // PPLL path
      //

      // Count fragments material
      auto& count_fragments_material = *gpu_data.fill_materials[kCountFragmentsMaterial];

      setUniformAttributes(count_fragments_material, used_fill_props_const_, true, true);

      // Capture fragments material
      auto& capture_fragments_material =
          *gpu_data.fill_materials[kCaptureFragmentsMaterial];

      setUniformAttributes(
          capture_fragments_material, used_fill_props_const_, true, true);

      // Composite fragments material
      auto& composite_fragment_material =
          *gpu_data.fill_materials[kCompositeFragmentsMaterial];

      if (!prop_buf_loc_state_.ssbo_props.empty()) {
        auto* ssbo =
            (*prop_buf_loc_state_.ssbo_props.begin())->getSsboPtr(gpu_id)->unmapForDraw();
        CHECK(ssbo);
        composite_fragment_material.bindShaderStorageBufferToBlock(getFillBlockName(),
                                                                   ssbo);
        composite_fragment_material.setUniformAttribute(
            "ssboMaxIndex", ssbo->getLayoutManager().numItems() - 1);
      }

      setUniformAttributes(
          composite_fragment_material, used_fill_props_const_, false, false);
    } else {
      // Stencil / cover path
      auto& stencil_material = *gpu_data.fill_materials[kStencil];
      setUniformAttributes(stencil_material, used_fill_props_const_, true, true);

      auto& cover_material = *gpu_data.fill_materials[kCover];
      setUniformAttributes(cover_material, used_fill_props_const_, false, true);
      if (prop_buf_loc_state_.ssbo_props.size()) {
        // the same ssbo should be used for all ssbo
        // props, so only need to grab from first one
        auto* ssbo =
            (*prop_buf_loc_state_.ssbo_props.begin())->getSsboPtr(gpu_id)->unmapForDraw();
        CHECK(ssbo);

        // Validate SSBO item counts
        auto indvbo_bounds = poly_table->getIndirectDrawVertexBuffer_bounds(gpu_id);
        CHECK(indvbo_bounds);
        CHECK(ssbo->getLayoutManager().numItems() == indvbo_bounds->numItems());

        cover_material.bindShaderStorageBufferToBlock(getFillBlockName(), ssbo);
      }
    }
  }
  if (!gpu_data.stroke_materials.empty()) {
    auto& stroke_material = *gpu_data.stroke_materials[0];
    setUniformAttributes(stroke_material, used_stroke_props_const_, false, true);

    if (prop_buf_loc_state_.ssbo_props.size()) {
      // the same SSBO should be used for all SSBO
      // props, so only need to grab from first one
      auto* ssbo =
          (*prop_buf_loc_state_.ssbo_props.begin())->getSsboPtr(gpu_id)->unmapForDraw();
      CHECK(ssbo);

      // Validate SSBO item counts
      auto indvbo_lines = poly_table->getIndirectDrawVertexBuffer_lines(gpu_id);
      CHECK(indvbo_lines);
      CHECK(ssbo->getLayoutManager().numItems() == indvbo_lines->numItems());

      stroke_material.bindShaderStorageBufferToBlock(getStrokeBlockName(), ssbo);
      stroke_material.setUniformAttribute("uSSBOIndexBase", static_cast<int32_t>(0));
    }
  }
}

void PolyMark::setUniformAttributes(gfx::Material& active_material,
                                    const BaseRenderPropertyConstSet& props,
                                    const bool is_stencil_pass,
                                    const bool requires_projection) {
  RENDER_LOG_SCOPE();

  if (!is_stencil_pass) {
    for (auto const* prop : prop_buf_loc_state_.vbo_props) {
      if (props.find(prop) != props.end() &&
          active_material.hasVertexAttribute(prop->getName())) {
        const auto& scale_ref = prop->getScaleReference();
        if (scale_ref != nullptr) {
          RENDER_LOG() << "bind vbo property: " << prop->getName();
          scale_ref->bindUniforms(active_material, "_" + prop->getName());
        }
      }
    }

    for (auto const* prop : prop_buf_loc_state_.ssbo_props) {
      if (props.find(prop) != props.end()) {
        const auto& scale_ref = prop->getScaleReference();
        if (scale_ref != nullptr) {
          RENDER_LOG() << "bind ssbo property: " << prop->getName();
          scale_ref->bindUniforms(active_material, "_" + prop->getName());
        }
      }
    }

    for (auto const* prop : prop_buf_loc_state_.uniform_props) {
      if (props.find(prop) != props.end()) {
        const auto& scale_ref = prop->getScaleReference();
        if (scale_ref != nullptr) {
          scale_ref->bindUniforms(active_material, "_" + prop->getName());
        }

        prop->setUniformAttribute(active_material, prop->getName());
      }
    }

    for (auto const* prop : prop_buf_loc_state_.decimal_props) {
      if (props.find(prop) != props.end()) {
        prop->setDecimalScaleUniformAttribute(active_material);
      }
    }

    BaseMark::bindIDPropUniformAttributes(active_material);
  }

  if (requires_projection) {
    BaseMark::setProjectionUniformAttributes(active_material);

    active_material.setUniformAttribute("uViewProjMatrix",
                                        ctx_.getViewProjMatrix().getDataArrayRef());
    if (hasProjection()) {
      active_material.setViewportAttributes(0, 0, ctx_.getWidth(), ctx_.getHeight());
    }
  }
}

void PolyMark::updateRenderPropertyGpuResources(const std::vector<GpuId>& add_gpus,
                                                const std::vector<GpuId>& remove_gpus) {
  BaseRenderPropertySet props(used_fill_props_);
  props.insert(used_stroke_props_.begin(), used_stroke_props_.end());
  for (auto const& prop : props) {
    prop->initGpuResources(add_gpus, remove_gpus);
  }
}

CommonRenderPassTypeBits PolyMark::getRequiredCommonRenderPassTypes() const {
  return CommonRenderPassTypeBits::kAllAttachments |
         CommonRenderPassTypeBits::kDepthStencilThenAll;
}

void PolyMark::drawFillPPLL(const gfx::DeviceContext& device_ctx,
                            PerGpuData& mark_gpu_data,
                            gfx::Framebuffer& framebuffer,
                            const int accumulator_index) {
  RENDER_LOG_SCOPE_P(device_ctx.getGpuId());

  CHECK(data_);
  auto poly_table = std::dynamic_pointer_cast<BaseQueryPolyDataTable>(data_);
  CHECK(poly_table);

  // Get Gpu data
  auto& root_gpu_data = mark_gpu_data.getRootPerGpuData();
  bool do_hit_testing = ctx_.doHitTest() && render_props_->ids.size();

  //
  // Get framebuffer attachments since we write to them directly with imageStore
  //
  auto& attachment_mgr = framebuffer.getAttachmentManager();
  auto& output_rgb_texture =
      *attachment_mgr.getAttachmentTexture(gfx::Framebuffer::Attachment::kColor0);
  auto& composite_material = *mark_gpu_data.fill_materials[kCompositeFragmentsMaterial];
  composite_material.setImageLoadStoreAttribute("outputImageMS", output_rgb_texture);
  if (do_hit_testing) {
    composite_material.setImageLoadStoreAttribute(
        "outputIDA",
        *attachment_mgr.getAttachmentTexture(gfx::Framebuffer::Attachment::kColor1));
    composite_material.setImageLoadStoreAttribute(
        "outputIDB",
        *attachment_mgr.getAttachmentTexture(gfx::Framebuffer::Attachment::kColor2));
    composite_material.setImageLoadStoreAttribute(
        "outputResultCacheId",
        *attachment_mgr.getAttachmentTexture(gfx::Framebuffer::Attachment::kColor3));
  }

  //
  // Draw setup and lambda
  //
  CHECK(!mark_gpu_data.fill_primitive_assemblies.empty());
  auto const gpu_id = device_ctx.getGpuId();
  auto const* vbo = mark_gpu_data.fill_primitive_assemblies[0]->getVertexBuffer();
  CHECK(vbo);
  auto const* indvbo_polys = poly_table->getIndirectDrawVertexBuffer_polys(gpu_id);
  CHECK(indvbo_polys);
  auto const num_polys_to_draw = indvbo_polys->numItems();

  auto empty_rp_and_fb = root_gpu_data.getEmptyRenderPassAndFramebuffer();
  auto& empty_render_pass = empty_rp_and_fb.first;
  auto& empty_framebuffer = empty_rp_and_fb.second;

  // Draw polygons lambda
  auto draw_polygons_callback = [&](gfx::CommandList& cmd_list,
                                    std::string_view label,
                                    gfx::Pipeline& draw_pipeline,
                                    uint32_t num_polys,
                                    uint32_t first_poly) {
    cmd_list.pushLabel(label)
        .beginRenderPass(empty_render_pass, empty_framebuffer)
        .drawIndirect(draw_pipeline, *vbo, *indvbo_polys, num_polys, first_poly)
        .endRenderPass()
        .popLabel();
  };

  CHECK(mark_gpu_data.ppll_render);
  auto& ppll_render = mark_gpu_data.ppll_render;

  ppll_render->renderBegin(ctx_.getWidth(),
                           ctx_.getHeight(),
                           output_rgb_texture,
                           draw_polygons_callback,
                           num_polys_to_draw,
                           gfx::PPLLRender::ColorOutputMode::kNormal);

  // Count fragments and return if rendering complete
  // (fragment count == 0 or debug visualization ran)
  if (!ppll_render->countFragmentsAndComputeStats()) {
    return;
  }

  // Allocate list storage
  ppll_render->prepareStorage(0ul);

  //
  // Update capture material
  //
  auto& capture_material = *mark_gpu_data.fill_materials[kCaptureFragmentsMaterial];

  auto const* ssbo_poly_rowids = poly_table->getShaderStorageBuffer_poly_rowids(gpu_id);
  CHECK(ssbo_poly_rowids);
  capture_material.bindShaderStorageBufferToBlock("POLY_CAPTURE_POLYGON_ID_SSBO",
                                                  ssbo_poly_rowids);

  //
  // Transition framebuffer attachment(s) to kGeneral layout for storage image
  //
  auto& cmd_list = device_ctx.getCommandList();

  cmd_list.pushLabel("Image layout");
  if (do_hit_testing) {
    cmd_list.transitionFramebufferLayout(framebuffer, gfx::ImageLayout::kGeneral);
  } else {
    cmd_list
        .imageMemoryBarrier(output_rgb_texture,
                            gfx::ImageMemoryBarrierType::kImageLayout,
                            gfx::ImageLayout::kGeneral)
        .popLabel();
  }

  //
  // Capture and composite batches
  //

  // Get batch info
  auto const& poly_draw_batch_info = poly_table->getPolyDrawBatchInfo(gpu_id);
  auto const& num_polys_per_batch = poly_draw_batch_info.num_polys;

  ppll_render->captureAndComposite(num_polys_per_batch);

  //
  // Restore framebuffer layout before returning
  //

  cmd_list.pushLabel("Image layout");
  if (do_hit_testing) {
    cmd_list.transitionFramebufferLayout(framebuffer, gfx::ImageLayout::kAttachment);
  } else {
    cmd_list.imageMemoryBarrier(output_rgb_texture,
                                gfx::ImageMemoryBarrierType::kImageLayout,
                                gfx::ImageLayout::kAttachment);
  }
  cmd_list.popLabel().flush("Framebuffer layout",
                            gfx::CommandList::SubmitType::kImmediateReturn);
}

// Enable draw loop timing
// - Enable timer code and printing of results to stdout
// - Disable stroke pass
// - Call waitForCompletion before and after the draw loop which will wait on all
//   pending commands in Vulkan
#define PROFILE_DRAW_LOOP 0

void PolyMark::drawFillStencilThenCover(const gfx::DeviceContext& device_ctx,
                                        PerGpuData& mark_gpu_data,
                                        gfx::Framebuffer& framebuffer,
                                        const int accumulator_index) {
  for (auto& fm : mark_gpu_data.fill_materials) {
    fm->updateDescriptorSets();
  }

#if PROFILE_DRAW_LOOP == 1
  device_ctx.getCommandExecutor().waitForCompletion(true);

  auto clock_begin = timer_start();
  int total_bounds = 0;
  int total_poly_fans = 0;
  int total_ds_passes = 0;
#endif  // PROFILE_DRAW_LOOP

  CHECK(!mark_gpu_data.fill_primitive_assemblies.empty());
  auto const gpu_id = device_ctx.getGpuId();
  auto const* vbo = mark_gpu_data.fill_primitive_assemblies[0]->getVertexBuffer();
  CHECK(vbo);
  auto poly_table = std::dynamic_pointer_cast<BaseQueryPolyDataTable>(data_);
  CHECK(poly_table);
  auto const* indvbo_polys = poly_table->getIndirectDrawVertexBuffer_polys(gpu_id);
  CHECK(indvbo_polys);
  auto const* indvbo_bounds = poly_table->getIndirectDrawVertexBuffer_bounds(gpu_id);
  CHECK(indvbo_bounds);

  auto const num_polys = indvbo_bounds->numItems();
  // TODO(scb) use push constant [BE-5366]
  mark_gpu_data.fill_materials[kCover]->setUniformAttribute(
      "totalNumPolys", std::max(1u, static_cast<uint32_t>(num_polys)));

  auto const& root_gpu_data = mark_gpu_data.getRootPerGpuData();

  auto& ds_render_pass = root_gpu_data.getCommonRenderPass(
      CommonRenderPassType::kDepthStencilThenAll, needsMultisampleEnabled());
  auto& ds_framebuffer = root_gpu_data.getFramebufferForCommonRenderPass(
      CommonRenderPassType::kDepthStencilThenAll, needsMultisampleEnabled());

  auto& cmd_list = root_gpu_data.getCommandList();

  // do we have any render groups?
  auto const& poly_draw_batch_info = poly_table->getPolyDrawBatchInfo(gpu_id);
  auto const& num_rows_per_render_group = poly_draw_batch_info.num_rows;
  auto const& num_polys_per_render_group = poly_draw_batch_info.num_polys;
  auto const num_render_groups = num_rows_per_render_group.size();
  if (num_render_groups) {
    cmd_list.pushLabel("Poly rgroups fill");
    //
    // stencil-then-cover each render group in turn
    //
#if PROFILE_DRAW_LOOP
    total_ds_passes += poly_draw_batch_info.size();
#endif  // PROFILE_DRAW_LOOP
    uint32_t poly_fan_start{0u};
    uint32_t bounds_start{0u};
    const bool use_ssbo = prop_buf_loc_state_.ssbo_props.size() > 0u;
    for (uint32_t rg = 0u; rg < num_render_groups; rg++) {
      // how many polys and bounds in this group
      auto const num_bounds = num_rows_per_render_group[rg];
      auto const num_poly_fans = num_polys_per_render_group[rg];
      CHECK_GE(num_bounds, 1u);
      CHECK_GE(num_poly_fans, 1u);

#if PROFILE_DRAW_LOOP
      total_bounds += num_bounds;
      total_poly_fans += num_poly_fans;
#endif  // PROFILE_DRAW_LOOP

      cmd_list.pushLabel("stencil");
      cmd_list.beginRenderPass(ds_render_pass, ds_framebuffer)
          .drawIndirect(*mark_gpu_data.graphics_pipelines[kStencil],
                        *vbo,
                        *indvbo_polys,
                        num_poly_fans,
                        poly_fan_start)
          .popLabel()  // stencil
          .nextSubpass();
      cmd_list.pushLabel("cover");
      if (use_ssbo) {
        // set SSBO index base
        cmd_list.setPushConstantUInt32(*mark_gpu_data.graphics_pipelines[kCover],
                                       "uSSBOIndexBase",
                                       ShaderStageBits::kVertex,
                                       static_cast<int32_t>(bounds_start));
      }
      cmd_list
          .drawIndirect(*mark_gpu_data.graphics_pipelines[kCover],
                        *vbo,
                        *indvbo_bounds,
                        num_bounds,
                        bounds_start)
          .endRenderPass();
      cmd_list.popLabel();  // cover

      if (cmd_list.getCount() > gfx::CommandList::kMaxCommandsPerSubmit) {
        cmd_list.flush("PolyMark Fill interm",
                       gfx::CommandList::SubmitType::kImmediateReturn);
      }

      poly_fan_start += num_poly_fans;
      bounds_start += num_bounds;
    }
    cmd_list.popLabel();  // draw fill
  } else {
    //
    // No render groups defined
    // Render all the polys and bounds in one pass this may result in overlap
    // artifacts
    //
    cmd_list.pushLabel("Poly draw")
        .beginRenderPass(ds_render_pass, ds_framebuffer)
        .drawIndirect(*mark_gpu_data.graphics_pipelines[kStencil],
                      *vbo,
                      *indvbo_polys,
                      indvbo_polys->numItems())
        .nextSubpass()
        .drawIndirect(*mark_gpu_data.graphics_pipelines[kCover],
                      *vbo,
                      *indvbo_bounds,
                      indvbo_bounds->numItems())
        .endRenderPass()
        .popLabel();
  }
  // Ensure all commands have been submitted
  cmd_list.flush("PolyMark Fill final", gfx::CommandList::SubmitType::kImmediateReturn);

#if PROFILE_DRAW_LOOP
  device_ctx.getCommandExecutor().waitForCompletion(PROFILE_DRAW_LOOP);
#endif
}

#define PROFILE_FILL false
bool PolyMark::draw(const gfx::DeviceContext& device_ctx,
                    const PerGpuData& mark_gpu_data,
                    gfx::Framebuffer& framebuffer,
                    const int accumulator_index) {
  RENDER_LOG_SCOPE_P(device_ctx.getGpuId());
  // NOTE: shader should have been updated before calling this
  CHECK(data_);
  auto const& root_gpu_data = mark_gpu_data.getRootPerGpuData();

  doManualClear(root_gpu_data, accumulator_index, framebuffer);

#if PROFILE_FILL
  auto clock_begin = timer_start();
#endif

  if (!mark_gpu_data.fill_materials.empty()) {
    if (use_ppll_for_fill_) {
      drawFillPPLL(device_ctx,
                   const_cast<PerGpuData&>(mark_gpu_data),
                   framebuffer,
                   accumulator_index);
    } else {
      drawFillStencilThenCover(device_ctx,
                               const_cast<PerGpuData&>(mark_gpu_data),
                               framebuffer,
                               accumulator_index);
    }
  }

#if PROFILE_FILL
  device_ctx.getCommandExecutor().waitForCompletion(true);
  auto const wall_time = timer_stop(clock_begin);
  std::cout << "total time for fill: " << wall_time << "(ms)" << std::endl;
#endif

  // now draw outlines
#if PROFILE_DRAW_LOOP == 0
  if (!mark_gpu_data.stroke_materials.empty()) {
    for (auto& sm : mark_gpu_data.stroke_materials) {
      sm->updateDescriptorSets();
    }

    // reset the ubo to null and re-grab if there are stroke-related props in it
    CHECK(!mark_gpu_data.stroke_primitive_assemblies.empty());

    auto const gpu_id = device_ctx.getGpuId();
    auto* vbo = mark_gpu_data.stroke_primitive_assemblies[0]->getVertexBuffer();
    CHECK(vbo);
    auto poly_table = std::dynamic_pointer_cast<BaseQueryPolyDataTable>(data_);
    CHECK(poly_table);
    auto* indvbo_lines = poly_table->getIndirectDrawVertexBuffer_lines(gpu_id);
    CHECK(indvbo_lines);

    auto const num_items = indvbo_lines->numItems();
    auto& cmd_list = root_gpu_data.getCommandList();
    cmd_list.pushLabel("Poly stroke")
        .setPushConstantUInt32(*mark_gpu_data.graphics_pipelines[outline_pipeline_index_],
                               "totalNumItems",
                               ShaderStageBits::kVertex,
                               std::max(num_items, 1u));

    auto& render_pass = root_gpu_data.getCommonRenderPass(
        CommonRenderPassType::kAllAttachments, needsMultisampleEnabled());

    cmd_list.beginRenderPass(render_pass, framebuffer)
        .drawIndirect(*mark_gpu_data.graphics_pipelines[outline_pipeline_index_],
                      *vbo,
                      *indvbo_lines,
                      num_items)
        .endRenderPass()
        .popLabel()
        .flush("PolyMark stroke", gfx::CommandList::SubmitType::kImmediateReturn);
  }
#endif  // PROFILE_DRAW_LOOP

#if PROFILE_DRAW_LOOP == 1
  auto const wall_time =
      timer_stop<std::chrono::steady_clock::time_point, std::chrono::microseconds>(
          clock_begin);
  std::cout << "  Wall time: " << wall_time << "  Total passes: " << total_ds_passes
            << "  Bounds: " << total_bounds << "  Fans: " << total_poly_fans
            << "  Max Commands: " << cmd_list.getMaxCount()
            << "  Arena bytes: " << cmd_list.getMemoryArenaSize() << std::endl;
#endif  // PROFILE_DRAW_LOOP

  return true;
}

PolyMark::operator std::string() const {
  return "PolyMark " + std::string(ctx_.getRenderSessionKey());
}

}  // namespace QueryRenderer
