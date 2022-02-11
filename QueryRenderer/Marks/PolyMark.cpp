#include "QueryRenderer/Marks/PolyMark.h"

#include <algorithm>
#include <regex>
#include <vector>

#include "GfxDriver/Commands/CommandList.h"
#include "GfxDriver/Objects/TileBuilder.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/Resources/Texture.h"
#include "GfxDriver/Resources/UniformBuffer.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Data/QueryPolyDataTable.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/Marks/MarkProjectionShaderPolicy.h"
#include "QueryRenderer/Marks/Utils.h"
#include "QueryRenderer/Projections/Projection.h"
#include "QueryRenderer/Utils/PPLLConstants.h"
#include "QueryRenderer/Utils/PPLLUtils.h"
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
    , fill_color_(this, "fillColor", ctx, true, false)
    , fill_opacity_(this, "fillOpacity", ctx, true, false)
    , stroke_color_(this, "strokeColor", ctx, true, false)
    , stroke_width_(this, "strokeWidth", ctx)
    , stroke_opacity_(this, "strokeOpacity", ctx)
    , line_join_(this,
                 "lineJoin",
                 QueryDataType::LINE_JOIN_ENUM,
                 ctx,
                 false,
                 true,
                 false,
                 convertStringToLineJoinEnum)
    , miter_limit_(this, "miterLimit", ctx, false)
    , use_ppll_for_fill_{ctx.getGlobalContext().usePPLLPolyRendering()}
    , ppll_specialization_size_{0u}
    , outline_pipeline_index_{use_ppll_for_fill_ ? static_cast<int>(kOutlinePPLL)
                                                 : static_cast<int>(kOutlineLegacy)} {
  used_fill_props_ = {&x_, &y_, &opacity_, &fill_color_, &fill_opacity_},
  used_stroke_props_ = {&x_,
                        &y_,
                        &opacity_,
                        &stroke_color_,
                        &stroke_width_,
                        &stroke_opacity_,
                        &line_join_,
                        &miter_limit_};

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

    const auto obj_num_check = BaseMark::validateNumPropFunc(*this);
    const auto obj_color_check = BaseMark::validateColorPropFunc(*this);
    const auto obj_enum_check = BaseMark::validateEnumPropFunc(*this);
    const auto init_prop_func = [this, data_changed](const auto& prop_loc,
                                                     auto* prop,
                                                     auto validate_type_func,
                                                     auto post_update_func,
                                                     auto post_data_update_func,
                                                     auto post_up_to_date_func,
                                                     auto post_empty_func) {
      return BaseMark::initPropFromJSONObj(&ctx_,
                                           data_,
                                           data_changed,
                                           prop_loc,
                                           prop,
                                           properties_json_path_,
                                           validate_type_func,
                                           post_update_func,
                                           post_data_update_func,
                                           post_up_to_date_func,
                                           post_empty_func);
    };

    init_prop_func(
        prop_loc,
        &x_,
        obj_num_check,
        nullptr,
        nullptr,
        nullptr,
        [this, &prop_loc](const JSONLocation&) {
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              prop_loc,
              "\"" + x_.getName() + "\" mark property must exist for poly marks."));
        });

    init_prop_func(
        prop_loc,
        &y_,
        obj_num_check,
        nullptr,
        nullptr,
        nullptr,
        [this, &prop_loc](const JSONLocation&) {
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              prop_loc,
              "\"" + y_.getName() + "\" mark property must exist for poly marks."));
        });

    const bool prev_is_fill_enabled = doFill();
    const bool prev_is_stroke_enabled = doStroke();

    init_prop_func(prop_loc,
                   &opacity_,
                   obj_num_check,
                   nullptr,
                   nullptr,
                   nullptr,
                   [this](const JSONLocation&) { opacity_.initializeValue(1.0f); });

    const auto prev_fill_color_type = fill_color_.getColorType();
    init_prop_func(prop_loc,
                   &fill_color_,
                   obj_color_check,
                   nullptr,
                   nullptr,
                   nullptr,
                   [this](const JSONLocation&) {
                     fill_color_.initializeValue(gfx::ColorUnion(0.0f, 0.0f, 0.0f, 1.0f));
                   });

    init_prop_func(prop_loc,
                   &fill_opacity_,
                   obj_num_check,
                   nullptr,
                   nullptr,
                   nullptr,
                   [this](const JSONLocation&) { fill_opacity_.initializeValue(1.0f); });

    // validate the opacities with accumulation rendering
    // opacity/fillOpacity must be a uniform set to 1.0 if accumulation
    // is activated on the fillColor
    // TODO(croot): use opacity as a weight when accumulating
    // NOTE: as of 02/22/2018, accumulation rendering has not been activated
    // for polys, but leaving the following check preemptively.
    // TODO(scb): Boilerplate to move into scale builder validation
    const auto& fill_color_scale = fill_color_.getScaleReference();
    RUNTIME_EX_ASSERT(
        !fill_color_scale ||
            fill_color_scale->getAccumulatorType() == AccumulatorType::kUndefined ||
            (!opacity_.isDataDriven() && opacity_.getUniformValue() >= 1.0f &&
             !fill_opacity_.isDataDriven() && fill_opacity_.getUniformValue() >= 1.0f),
        RapidJSONUtils::createJsonParseError(
            prop_loc,
            "Color property \"" + fill_color_.getName() +
                "\" is referencing an accumulator scale. The \"" + opacity_.getName() +
                "\" and \"" + fill_opacity_.getName() +
                "\" properties need to be explicitly set to 1 (without a scale "
                "reference) or removed "
                "from the vega. Opacities < 1 are currently unsupported with "
                "accumulation rendering."));

    const auto is_fill_enabled = doFill();
    if (is_fill_enabled != prev_is_fill_enabled ||
        (is_fill_enabled && fill_color_.getColorType() != prev_fill_color_type)) {
      setShaderDirty();
    }

    init_prop_func(prop_loc,
                   &stroke_width_,
                   obj_num_check,
                   nullptr,
                   nullptr,
                   nullptr,
                   [this](const JSONLocation&) { stroke_width_.initializeValue(0); });

    init_prop_func(prop_loc,
                   &line_join_,
                   obj_enum_check,
                   nullptr,
                   nullptr,
                   nullptr,
                   [this](const JSONLocation&) {
                     line_join_.initializeValue(static_cast<int>(LineJoinType::kMiter));
                   });

    init_prop_func(prop_loc,
                   &miter_limit_,
                   obj_num_check,
                   nullptr,
                   nullptr,
                   nullptr,
                   [this](const JSONLocation&) {
                     // set default miterLimit to 10.0
                     miter_limit_.initializeValue(10.0);
                   });

    const auto prev_stroke_color_type = stroke_color_.getColorType();
    init_prop_func(
        prop_loc,
        &stroke_color_,
        obj_color_check,
        nullptr,
        nullptr,
        nullptr,
        [this](const JSONLocation&) {
          stroke_color_.initializeValue(gfx::ColorUnion(1.0f, 1.0f, 1.0f, 1.0f));
        });

    init_prop_func(
        prop_loc,
        &stroke_opacity_,
        obj_num_check,
        nullptr,
        nullptr,
        nullptr,
        [this](const JSONLocation&) { stroke_opacity_.initializeValue(1.0f); });

    const auto is_stroke_enabled = doStroke();
    if (is_stroke_enabled != prev_is_stroke_enabled ||
        (is_stroke_enabled && stroke_color_.getColorType() != prev_stroke_color_type)) {
      setShaderDirty();
    }

    initIds(data_changed);

    if (init || data_changed) {
      updateProps(getUsedProps());
    }

    updateVisibility(is_fill_enabled || is_stroke_enabled);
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
  BaseMark::insertPropertyCodeInShaderBuilders(builders,
                                               props,
                                               MarkProjectionShaderPolicy({&x_, &y_}),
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

bool PolyMark::doFill() {
  return (fill_color_.isDataDriven() || fill_color_.getUniformValue().opacity() > 0) &&
         (fill_opacity_.isDataDriven() || fill_opacity_.getUniformValue() > 0) &&
         (opacity_.isDataDriven() || opacity_.getUniformValue() > 0);
}

bool PolyMark::doStroke() {
  return (stroke_width_.isDataDriven() || stroke_width_.getUniformValue() > 0) &&
         (stroke_color_.isDataDriven() ||
          stroke_color_.getUniformValue().opacity() > 0) &&
         (stroke_opacity_.isDataDriven() || stroke_opacity_.getUniformValue() > 0) &&
         (opacity_.isDataDriven() || opacity_.getUniformValue() > 0);
}

void PolyMark::updateShader() {
  RENDER_LOG_SCOPE() << "building glsl shaders";
  ctx_.clearMarkShaders(*this);

  bool do_fill = doFill();
  auto& shader_mgr = ctx_.getShaderManager();
  if (do_fill) {
    // PPLL path
    if (use_ppll_for_fill_) {
      auto fragment_count_builders = shader_mgr.createBuilderVector(
          {{"Marks/ppllPolyTemplate_count.vert"}, {"Marks/ppllPolyTemplate_count.frag"}});

      auto fragment_capture_builders =
          shader_mgr.createBuilderVector({{"Marks/ppllPolyTemplate_capture.vert"},
                                          {"Marks/ppllPolyTemplate_capture.frag"}});

      fragment_capture_builders[1]->setExternalUniformBuffers({"PPLL_CAPTURE_TILES_UBO"});
      auto num_samples_str = std::to_string(ctx_.getGlobalContext().getNumSamples());
      auto num_tiles_str = std::to_string(kNumPPLLTiles);
      auto tile_offset_str = std::to_string(kTileIndexPushConstantOffset);

      fragment_capture_builders[1]->replaceFirstTag("numSamples", num_samples_str);
      fragment_capture_builders[1]->replaceFirstTag("numTiles", num_tiles_str);
      fragment_capture_builders[1]->replaceFirstTag("tileIndexOffset", tile_offset_str);

      auto fragment_composite_builders =
          shader_mgr.createBuilderVector({{"Marks/ppllPolyTemplate_composite.comp"}});

      fragment_composite_builders[0]->setExternalUniformBuffers(
          {"COMP_FRAGMENTS_TILES_UBO"});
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
      BaseMark::setColorConvertSubroutines(*fragment_composite_builders[0], fill_color_);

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
      BaseMark::setColorConvertSubroutines(*poly_cover_builders[0], fill_color_);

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

  bool do_stroke = doStroke();
  if (do_stroke) {
    auto line_builders = shader_mgr.createBuilderVector({{"Marks/lineTemplate.vert"},
                                                         {"Marks/lineTemplate.frag"},
                                                         {"Marks/lineTemplate.geom"}});

    buildShaders(
        line_builders, used_stroke_props_const_, getStrokeBlockName(), "lineData", true);
    line_builders[2]->replaceFirstTag("doStrokeAccum", std::to_string(false));

    buildSubroutineBindings(*line_builders[0], used_stroke_props_const_);
    buildSubroutineBindings(*line_builders[1], used_stroke_props_const_);
    BaseMark::setColorConvertSubroutines(*line_builders[0], stroke_color_);

    ctx_.buildMarkShaders(
        *this, MarkGpuResourceSlot::kStroke, "PolyMark Stroke", std::move(line_builders));
  }

  shader_dirty_ = false;

  // set the props dirty to force a rebind with the new shader
  setPropsDirty();
}

std::vector<gfx::PushConstantRange> PolyMark::capture_and_comp_push_constants = {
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
    if (!pipeline_descriptors_[kCountFragments]) {
      CHECK(!pipeline_descriptors_[kCaptureFragments]);
      CHECK(!pipeline_descriptors_[kOutlinePPLL]);
      pipeline_descriptors_[kCountFragments] =
          std::make_unique<gfx::PipelineDescriptor>();
      pipeline_descriptors_[kCaptureFragments] =
          std::make_unique<gfx::PipelineDescriptor>();
      pipeline_descriptors_[kCaptureFragments]->setPushConstantRanges(
          capture_and_comp_push_constants);
      pipeline_descriptors_[kOutlinePPLL] = std::make_unique<gfx::PipelineDescriptor>();
      CHECK(pipeline_descriptors_[kCountFragments]);
      CHECK(pipeline_descriptors_[kCaptureFragments]);
      CHECK(pipeline_descriptors_[kOutlinePPLL]);
    }

    pipeline_descriptors_[kCountFragments]->setEnableMultisample(
        needsMultisampleEnabled());

    pipeline_descriptors_[kCaptureFragments]->setEnableMultisample(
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
    pipeline_descriptors_[kStencil]->setColorMask(false);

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
    pipeline_descriptors_[kCover]->setColorMask(true);
    pipeline_descriptors_[kCover]->clearPushConstantRanges();
    if (prop_buf_loc_state_.ssbo_props.size()) {
      // Add push constant for ssbo index
      pipeline_descriptors_[kCover]->insertPushConstantRange(
          ShaderStageBits::kVertex, 0, sizeof(uint32_t));
    }
  }

  //
  // outline
  //
  pipeline_descriptors_[outline_pipeline_index_]->setEnableMultisample(
      needsMultisampleEnabled());
  pipeline_descriptors_[outline_pipeline_index_]->setEnableDepthTest(true);
  pipeline_descriptors_[outline_pipeline_index_]->clearPushConstantRanges();
  pipeline_descriptors_[outline_pipeline_index_]->insertPushConstantRange(
      ShaderStageBits::kVertex, 0, sizeof(uint32_t));
}

void PolyMark::buildPipelines(PerGpuData& per_gpu_data) {
  per_gpu_data.destroyPipelines();
  ppll_specialization_size_ = 0u;  // reset the cached overflow specialization size
  per_gpu_data.pipelines.resize(use_ppll_for_fill_ ? static_cast<int>(kNumPPLLStages)
                                                   : static_cast<int>(kNumLegacyStages));
  auto& resource_mgr = per_gpu_data.getResourceManager();
  auto& root_gpu_data = per_gpu_data.getRootPerGpuData();
  bool is_multisample_enabled = needsMultisampleEnabled();

  if (per_gpu_data.fill_primitive_assemblies.size() &&
      per_gpu_data.fill_primitive_assemblies[0]) {
    CHECK(per_gpu_data.fill_materials.size() && per_gpu_data.fill_materials[0]);

    if (use_ppll_for_fill_) {
      // PPLL path
      auto& empty_render_pass = root_gpu_data.getEmptyRenderPass();

      per_gpu_data.pipelines[kCountFragments] = resource_mgr.createPipeline(
          "PolyMark Count Fragments",
          pipeline_descriptors_[kCountFragments].get(),
          per_gpu_data.fill_materials[kCountFragments].get(),
          per_gpu_data.fill_primitive_assemblies[kCountFragments].get());
      per_gpu_data.pipelines[kCountFragments]->create(empty_render_pass);

      per_gpu_data.pipelines[kCaptureFragments] = resource_mgr.createPipeline(
          "PolyMark Capture Fragments",
          pipeline_descriptors_[kCaptureFragments].get(),
          per_gpu_data.fill_materials[kCaptureFragments].get(),
          per_gpu_data.fill_primitive_assemblies[kCaptureFragments].get());
      per_gpu_data.pipelines[kCaptureFragments]->create(empty_render_pass);

      static std::vector<gfx::SpecializationMapEntry> spec_map = {
          {0, 0, sizeof(uint32_t)}};
      per_gpu_data.pipelines[kCompositeFragments] = resource_mgr.createComputePipeline(
          "PolyMark Composite Fragments",
          per_gpu_data.fill_materials[kCompositeFragments].get(),
          spec_map,
          capture_and_comp_push_constants);
      // create default specialization (DEFAULT_MAX_UNIQUE_IDS)
      per_gpu_data.pipelines[kCompositeFragments]->create();
    } else {
      // Legacy path

      // stencil
      per_gpu_data.pipelines[kStencil] = resource_mgr.createPipeline(
          "PolyMark Stencil",
          pipeline_descriptors_[kStencil].get(),
          per_gpu_data.fill_materials[kStencil].get(),
          per_gpu_data.fill_primitive_assemblies[kStencil].get());
      per_gpu_data.pipelines[kStencil]->create(root_gpu_data.getCommonRenderPass(
          CommonRenderPassType::kDepthStencilThenAll, is_multisample_enabled));

      // cover
      per_gpu_data.pipelines[kCover] = resource_mgr.createPipeline(
          "PolyMark Cover",
          pipeline_descriptors_[kCover].get(),
          per_gpu_data.fill_materials[kCover].get(),
          per_gpu_data.fill_primitive_assemblies[kCover].get());
      per_gpu_data.pipelines[kCover]->create(
          per_gpu_data.getRootPerGpuData().getCommonRenderPass(
              CommonRenderPassType::kDepthStencilThenAll, is_multisample_enabled));
    }
  }

  if (per_gpu_data.stroke_primitive_assemblies.size() &&
      per_gpu_data.stroke_primitive_assemblies[0]) {
    CHECK(per_gpu_data.stroke_materials.size() && per_gpu_data.stroke_materials[0]);

    // outline
    per_gpu_data.pipelines[outline_pipeline_index_] =
        resource_mgr.createPipeline("PolyMark Outline",
                                    pipeline_descriptors_[outline_pipeline_index_].get(),
                                    per_gpu_data.stroke_materials[0].get(),
                                    per_gpu_data.stroke_primitive_assemblies[0].get());
    per_gpu_data.pipelines[outline_pipeline_index_]->create(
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
                 *gpu_data.fill_materials[kCountFragments],
                 attr_info_count_fragments);
    buildAttrMap(gpu_id,
                 prop_buf_loc_state_.vbo_props,
                 *gpu_data.fill_materials[kCaptureFragments],
                 attr_info_capture_fragments);
    gpu_data.fill_primitive_assemblies.push_back(
        resource_mgr.createPrimitiveAssembly("PolyMark (Fill, Count)",
                                             gfx::PrimitiveTopology::kTriangleFan,
                                             *gpu_data.fill_materials[kCountFragments],
                                             attr_info_count_fragments,
                                             nullptr));
    gpu_data.fill_primitive_assemblies.push_back(
        resource_mgr.createPrimitiveAssembly("PolyMark (Fill, Capture)",
                                             gfx::PrimitiveTopology::kTriangleFan,
                                             *gpu_data.fill_materials[kCaptureFragments],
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
      auto const& ppll_resources = gpu_data.getRootPerGpuData().getPPLLResources();
      auto render_width = ctx_.getWidth();
      auto render_height = ctx_.getHeight();

      // stats compute pipeline
      // TODO: This can be global
      auto& stats_material = *ppll_resources.fragment_tile_stats_material;

      stats_material.clearResourceBindingCache();
      stats_material.setImageLoadStoreAttribute("fragmentCounts",
                                                *ppll_resources.fragment_counts_texture,
                                                ppll_resources.fragment_counts_view_id);
      stats_material.bindShaderStorageBufferToBlock(
          "PPLL_STAT_COUNTERS_SSBO",
          static_cast<gfx::ShaderStorageBuffer*>(
              ppll_resources.fragment_stats_buffer.get()));
      stats_material.bindExternalUniformBufferToBlock(
          "FRAGMENT_STATS_TILES_UBO",
          static_cast<gfx::UniformBuffer*>(ppll_resources.tile_uniform_buffer.get()));

      stats_material.updateDescriptorSets();

      // Count fragments material
      auto& count_fragments_material = *gpu_data.fill_materials[kCountFragments];
      count_fragments_material.clearResourceBindingCache();
      count_fragments_material.setImageLoadStoreAttribute(
          "fragmentCount",
          *ppll_resources.fragment_counts_texture,
          ppll_resources.fragment_counts_view_id);
      setUniformAttributes(count_fragments_material, used_fill_props_const_, true, true);

      // Capture fragments material
      auto& capture_fragments_material = *gpu_data.fill_materials[kCaptureFragments];
      capture_fragments_material.clearResourceBindingCache();
      capture_fragments_material.setImageLoadStoreAttribute(
          "fragmentCount",
          *ppll_resources.fragment_counts_texture,
          ppll_resources.fragment_counts_view_id);
      capture_fragments_material.bindShaderStorageBufferToBlock(
          "PPLL_RECORD_COUNT_SSBO",
          static_cast<gfx::ShaderStorageBuffer*>(
              ppll_resources.fragment_alloc_buffer.get()));
      capture_fragments_material.bindExternalUniformBufferToBlock(
          "PPLL_CAPTURE_TILES_UBO",
          static_cast<gfx::UniformBuffer*>(ppll_resources.tile_uniform_buffer.get()));

      setUniformAttributes(
          capture_fragments_material, used_fill_props_const_, true, true);

      // Composite fragments material
      auto& composite_fragment_material = *gpu_data.fill_materials[kCompositeFragments];
      composite_fragment_material.clearResourceBindingCache();

      if (!prop_buf_loc_state_.ssbo_props.empty()) {
        auto* ssbo =
            (*prop_buf_loc_state_.ssbo_props.begin())->getSsboPtr(gpu_id)->unmapForDraw();
        CHECK(ssbo);
        composite_fragment_material.bindShaderStorageBufferToBlock(getFillBlockName(),
                                                                   ssbo);
        composite_fragment_material.setUniformAttribute(
            "ssboMaxIndex", ssbo->getLayoutManager().numItems() - 1);
      }
      composite_fragment_material.bindShaderStorageBufferToBlock(
          "PPLL_STATS_SSBO",
          static_cast<gfx::ShaderStorageBuffer*>(
              ppll_resources.fragment_stats_buffer.get()));
      composite_fragment_material.setImageLoadStoreAttribute(
          "fragmentCount",
          *ppll_resources.fragment_counts_texture,
          ppll_resources.fragment_counts_view_id);
      composite_fragment_material.bindExternalUniformBufferToBlock(
          "COMP_FRAGMENTS_TILES_UBO",
          static_cast<gfx::UniformBuffer*>(ppll_resources.tile_uniform_buffer.get()));
      composite_fragment_material.setUniformAttribute("imageWidth", render_width);
      composite_fragment_material.setUniformAttribute("imageHeight", render_height);
      setUniformAttributes(
          composite_fragment_material, used_fill_props_const_, false, false);
    } else {
      // Stencil / cover path
      auto& stencil_material = *gpu_data.fill_materials[kStencil];
      stencil_material.clearResourceBindingCache();
      setUniformAttributes(stencil_material, used_fill_props_const_, true, true);

      auto& cover_material = *gpu_data.fill_materials[kCover];
      cover_material.clearResourceBindingCache();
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
    stroke_material.clearResourceBindingCache();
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

//
// Color output modes for debugging
//
enum class ColorOutputMode {
  // Standard output (no debug)
  kNormal,
  // ppllDebugVisualizer shader controls
  // Does not gather or composite fragments
  kFragmentDensityMono,
  kFragmentDensityColor,
  kFragmentCountMono,
  kFragmentCountColor,
  // Fragment compositor shader controls
  // Resolves polygon IDs
  kPolyID,
  kIDA,
  // offsets for setting uniforms
  kBeginStatsVis = kFragmentDensityMono,
  kEndStatsVis = kPolyID,
  kBeginCompVis = kPolyID - 1
};

void draw_ppll_stats_visualization(const ColorOutputMode output_mode,
                                   const uint32_t render_width,
                                   const uint32_t render_height,
                                   const gfx::DeviceContext& device_ctx,
                                   const QueryRenderer::PPLLResources& ppll_resources,
                                   gfx::Texture& output_texture) {
  CHECK_LE(render_width, output_texture.getWidth());
  CHECK_LE(render_height, output_texture.getHeight());

  auto& viz_material = *ppll_resources.debug_visualizer_material;
  auto subgroup_size = device_ctx.getLimits().subgroup_size;

  viz_material.clearResourceBindingCache();
  viz_material.setUniformAttribute("imageWidth", render_width);
  viz_material.setUniformAttribute("imageHeight", render_height);
  viz_material.setUniformAttribute(
      "visualizeMode",
      static_cast<int>(output_mode) - static_cast<int>(ColorOutputMode::kBeginStatsVis));
  viz_material.setImageLoadStoreAttribute("outputImageMS", output_texture);
  viz_material.setImageLoadStoreAttribute("fragmentCount",
                                          *ppll_resources.fragment_counts_texture,
                                          ppll_resources.fragment_counts_view_id);
  viz_material.bindShaderStorageBufferToBlock(
      "PPLL_STAT_COUNTERS_SSBO",
      static_cast<gfx::ShaderStorageBuffer*>(ppll_resources.fragment_stats_buffer.get()));

  viz_material.updateDescriptorSets();

  device_ctx.getCommandList()
      .pushLabel("Debug Viz")
      .imageMemoryBarrier(output_texture,
                          gfx::ImageMemoryBarrierType::kImageLayout,
                          gfx::ImageLayout::kGeneral)
      .dispatchCompute(*ppll_resources.debug_visualizer_pipeline,
                       0u,
                       (render_width + subgroup_size - 1) / subgroup_size,
                       render_height,
                       1u)
      .imageMemoryBarrier(output_texture,
                          gfx::ImageMemoryBarrierType::kImageLayout,
                          gfx::ImageLayout::kAttachment)
      .popLabel()
      .flush("Debug Viz", gfx::CommandList::SubmitType::kWaitComplete);
}

// Dev mode compile constants
constexpr bool kPrintPPLLStats = false;
constexpr ColorOutputMode kColorOutputMode = ColorOutputMode::kNormal;
constexpr bool kAllowBatching = true;
constexpr bool kAllowTiling = true;

void PolyMark::drawFillPPLL(const gfx::DeviceContext& device_ctx,
                            PerGpuData& mark_gpu_data,
                            gfx::Framebuffer& framebuffer,
                            const int accumulator_index) {
  RENDER_LOG_SCOPE_P(device_ctx.getGpuId());

  CHECK(data_);
  auto poly_table = std::dynamic_pointer_cast<BaseQueryPolyDataTable>(data_);
  CHECK(poly_table);

  // Stats formatter
  auto& stats_stream = std::cout;
  static FormatStatsLogStreamItem<stats_stream> print_stat;

  // Get Gpu data
  auto& root_gpu_data = mark_gpu_data.getRootPerGpuData();
  auto const& ppll_resources = root_gpu_data.getPPLLResources();

  auto subgroup_size = device_ctx.getLimits().subgroup_size;
  auto render_width = ctx_.getWidth();
  auto render_height = ctx_.getHeight();

  // base tile size, ignoring edge pad with odd size images
  uint32_t tile_width = render_width / 2;
  uint32_t tile_height = render_height / 2;

  // TODO: [GFX-110] Add TileBuilder support for tile count driven queue generation
  // gfx::build_tile_queue(
  //     uniform_tiles, render_width, render_height, tile_width, tile_height);
  // CHECK_EQ(uniform_tiles.size(), 4u);

  uint32_t edge_tile_width = tile_width + (render_width % 2);
  uint32_t edge_tile_height = tile_height + (render_height % 2);
  int32_t itile_width = static_cast<int32_t>(tile_width);
  int32_t itile_height = static_cast<int32_t>(tile_height);

  std::vector<gfx::Rect2D> uniform_tiles = {
      {itile_width, itile_height, edge_tile_width, edge_tile_height},
      {itile_width, 0, edge_tile_width, tile_height},
      {0, itile_height, tile_width, edge_tile_height},
      {0, 0, tile_width, tile_height}};

  // Sort tiles largest to smallest
  // The fragment buffer is not cleared between tiles, instead head buffer pixels are set
  // to 0 by the composite shader.
  // If small tiles render before large tiles, then small tile list records can
  // contaminate the head region of the larger tiles
  std::sort(
      uniform_tiles.begin(),
      uniform_tiles.end(),
      [](const gfx::Rect2D& a, const gfx::Rect2D& b) { return a.w * a.h > b.w * b.h; });

  // Append full image as a "tile" to use when tiling is disabled by heuristics
  uniform_tiles.emplace_back(0, 0, render_width, render_height);

  // Update tiles shared UBO
  ppll_resources.tile_uniform_buffer->updateSubData(
      uniform_tiles.data(), sizeof(gfx::Rect2D) * kNumPPLLSharedUboTiles, 0);

  // size of largest tile
  uint32_t num_big_tile_pixels = edge_tile_width * edge_tile_height;

  // Tile indices for capture / comp loop
  static std::vector<uint32_t> tile_indices = {0, 1, 2, 3};
  static std::vector<uint32_t> image_tile_index = {kNumPPLLTiles};

  bool do_hit_testing = ctx_.doHitTest() && ids_.size();

  if constexpr (kPrintPPLLStats) {
    stats_stream << "\nW: " << render_width << " H: " << render_height;
    if (do_hit_testing) {
      stats_stream << "  Hit testing active";
    }
    stats_stream << std::endl;
  }

  //
  // Get framebuffer attachments since we write to them directly with imageStore
  //
  auto& attachment_mgr = framebuffer.getAttachmentManager();
  auto& output_rgb_texture =
      *attachment_mgr.getAttachmentTexture(gfx::Framebuffer::Attachment::kColor0);
  auto& composite_material = *mark_gpu_data.fill_materials[kCompositeFragments];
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

  auto& cmd_list = device_ctx.getCommandList();

  // Draw polygons lambda
  auto draw_polygons = [&](std::string_view label,
                           gfx::Pipeline& draw_pipeline,
                           uint32_t num_polys,
                           uint32_t first_poly) {
    cmd_list.pushLabel(label)
        .beginRenderPass(empty_render_pass, empty_framebuffer)
        .drawIndirect(draw_pipeline, *vbo, *indvbo_polys, num_polys, first_poly)
        .endRenderPass()
        .popLabel();
    cmd_list.imageMemoryBarrier(*ppll_resources.fragment_counts_texture,
                                gfx::ImageMemoryBarrierType::kFragmentShaderToCompute);
  };

  //
  // Count fragments
  //
  mark_gpu_data.fill_materials[kCountFragments]->updateDescriptorSets();
  ppll_resources.fragment_stats_material->updateDescriptorSets();

  // clear the per-pixel fragment counts image
  // TODO: more granular layout / barrier control. clearTexture can be heavy and
  // doesn't _guarantee_ a safe and efficient barrier setup
  cmd_list
      .clearTexture(*ppll_resources.fragment_counts_texture, gfx::ImageLayout::kGeneral)
      .flush("Clear counts", gfx::CommandList::SubmitType::kImmediateReturn);

  draw_polygons("Poly count frags",
                *mark_gpu_data.pipelines[kCountFragments],
                num_polys_to_draw,
                0u);

  // Check for stats count visualization
  if constexpr ((kColorOutputMode >= ColorOutputMode::kBeginStatsVis) &&
                (kColorOutputMode < ColorOutputMode::kBeginCompVis)) {
    draw_ppll_stats_visualization(kColorOutputMode,
                                  render_width,
                                  render_height,
                                  device_ctx,
                                  ppll_resources,
                                  output_rgb_texture);
    return;
  }

  //
  // Get fragment count stats for uniform tiling
  //
  if constexpr (kPrintPPLLStats) {
    cmd_list.flush("Stats flush");
  }
  cmd_list.fillBuffer(ppll_resources.fragment_stats_buffer->getBuffer(),
                      0u,
                      sizeof(PPLLFragmentStats) * kNumPPLLTiles);

  auto& stats_pipeline = *ppll_resources.fragment_tile_stats_pipeline;
  auto stats_clock_start = timer_start();
  for (auto tile_index : tile_indices) {
    cmd_list
        .setPushConstantUInt32(
            stats_pipeline, "tileIndex", gfx::ShaderStageBits::kCompute, tile_index)
        .dispatchCompute(
            stats_pipeline,
            0u,
            (uniform_tiles[tile_index].w + subgroup_size - 1) / subgroup_size,
            uniform_tiles[tile_index].h,
            1u)
        .popLabel();
  }

  cmd_list.flush("Stats compute", gfx::CommandList::SubmitType::kWaitComplete);

  //
  // Read tile stats and aggregate into full render stats
  //
  std::vector<PPLLFragmentStats> tile_stats(kNumPPLLTiles);
  ppll_resources.fragment_stats_buffer->getData(
      tile_stats.data(), sizeof(PPLLFragmentStats) * kNumPPLLTiles);
  uint64_t max_tile_fragment_count = 0;
  uint64_t total_fragment_count = 0;
  uint32_t max_fragments_per_pixel = 0;

  for (auto const& stats : tile_stats) {
    max_tile_fragment_count = std::max(max_tile_fragment_count, stats.num_fragments);
    total_fragment_count += stats.num_deep_pixel_fragments;
    max_fragments_per_pixel =
        std::max(max_fragments_per_pixel, stats.max_fragments_per_pixel);
  }

  uint64_t stats_time = 0;
  if constexpr (kPrintPPLLStats) {
    stats_time =
        timer_stop<std::chrono::steady_clock::time_point, std::chrono::microseconds>(
            stats_clock_start);
  }

  //
  // Compute fragment buffer sizes (full render vs tiled)
  //
  uint32_t num_render_pixels = render_width * render_height;
  uint64_t full_fragment_buffer_size =
      (num_render_pixels + total_fragment_count) * sizeof(uint64_t);
  uint64_t tiled_fragment_buffer_size =
      (num_big_tile_pixels + max_tile_fragment_count) * sizeof(uint64_t);

  float fragment_to_poly_ratio =
      static_cast<float>(total_fragment_count) / static_cast<float>(num_polys_to_draw);

  if constexpr (kPrintPPLLStats) {
    stats_stream << "num polys: " << num_polys_to_draw << std::endl;

    stats_stream << "\nFragment stats:\n";
    print_stat("  compute and cpu time", stats_time, " (us)");

    print_stat("  max tile fragments", max_tile_fragment_count);
    print_stat("  total fragments", total_fragment_count);
    print_stat("  max fragments per pixel", max_fragments_per_pixel);
    print_stat("  fragment to poly ratio", fragment_to_poly_ratio);

    stats_stream << "\nFragment buffer (full)\n";
    print_stat("  head buffer bytes", num_render_pixels * sizeof(uint64_t));
    print_stat("  fragment bytes", total_fragment_count * sizeof(uint64_t));
    print_stat("  total bytes", full_fragment_buffer_size);
    stats_stream << "\nFragment buffer (tiles)\n";
    print_stat("  head buffer bytes", num_big_tile_pixels * sizeof(uint64_t));
    print_stat("  fragment bytes", max_tile_fragment_count * sizeof(uint64_t));
    print_stat("  total bytes", tiled_fragment_buffer_size);
    stats_stream << std::endl;
  }

  //
  // Apply batching and tiling heuristics
  //
  // Determine if we're batching
  const bool do_batch_rendering =
      kAllowBatching && max_fragments_per_pixel > DEFAULT_MAX_UNIQUE_IDS;

  // Check for tiling using poly count to fragment count ratio and memory size
  const bool do_tile_rendering =
      kAllowTiling && (fragment_to_poly_ratio > kMaxPPLLFragmentCountToPolyRatio ||
                       full_fragment_buffer_size > kMaxPPLLFullFragmentBufferSize);

  // Assign fragment buffer size and tile indices to use
  const uint64_t fragment_buffer_size =
      do_tile_rendering ? tiled_fragment_buffer_size : full_fragment_buffer_size;
  const std::vector<uint32_t>& render_tile_indices =
      do_tile_rendering ? tile_indices : image_tile_index;

  //
  // Allocate the fragment buffer
  //
  root_gpu_data.prepareFragmentBuffer(fragment_buffer_size);

  //
  // Update capture material
  //
  auto& capture_material = *mark_gpu_data.fill_materials[kCaptureFragments];
  // TODO: This could be in a separate shared descriptor set
  capture_material.bindShaderStorageBufferToBlock(
      "PPLL_RECORDS_SSBO",
      static_cast<gfx::ShaderStorageBuffer*>(ppll_resources.fragment_buffer.get()));
  auto const* ssbo_poly_rowids = poly_table->getShaderStorageBuffer_poly_rowids(gpu_id);
  CHECK(ssbo_poly_rowids);
  capture_material.bindShaderStorageBufferToBlock("POLY_CAPTURE_POLYGON_ID_SSBO",
                                                  ssbo_poly_rowids);

  capture_material.updateDescriptorSets();

  //
  // Update composite fragments material
  //
  // TODO: This could be in a separate shared descriptor set
  composite_material.bindShaderStorageBufferToBlock(
      "PPLL_RECORDS_SSBO",
      static_cast<gfx::ShaderStorageBuffer*>(ppll_resources.fragment_buffer.get()));

  composite_material.setUniformAttribute(
      "colorOutputMode",
      kColorOutputMode == ColorOutputMode::kNormal
          ? static_cast<int>(ColorOutputMode::kNormal)
          : static_cast<int>(kColorOutputMode) -
                static_cast<int>(ColorOutputMode::kBeginCompVis));

  composite_material.updateDescriptorSets();

  //
  // Transition framebuffer attachment(s) to kGeneral layout for storage image
  //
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
  // Clear fragment buffer heads
  //
  cmd_list.pushLabel("Clear list heads")
      .fillBuffer(ppll_resources.fragment_buffer->getBuffer(),
                  0u,
                  do_tile_rendering ? num_big_tile_pixels * sizeof(uint64_t)
                                    : num_render_pixels * sizeof(uint64_t))
      .bufferMemoryBarrier(ppll_resources.fragment_buffer->getBuffer(),
                           gfx::BufferMemoryBarrierType::kTransferToCompute)
      .popLabel();

  //
  // Capture and composite a batch of polygons lambda
  //
  struct {
    uint32_t overflow_pixel_count = 0u;
    uint32_t max_unique_ids = 0u;
  } composite_stats;
  static_assert(sizeof(composite_stats) <= sizeof(PPLLFragmentStats));

  //
  // Batch lambda
  //
  // Clear stats and alloc buffers
  // Set batch offset push constant for DrawID offset
  // Set tile index for capture and comp shaders via push constant
  // Draw polygons capturing fragments
  // Composite fragments with default unique ID limit
  // Read back composite stats and check for unique ID overflow
  // If overflow occurred, run a specialized composite with max fragments unique IDs
  uint32_t max_unique_ids = 0u;
  auto process_batch = [&](uint32_t batch_size,
                           uint32_t batch_offset,
                           const gfx::Rect2D& tile,
                           uint32_t tile_index) {
    // Clear buffers alloc and stats buffers
    cmd_list
        .fillBuffer(
            ppll_resources.fragment_alloc_buffer->getBuffer(), 0u, sizeof(uint32_t))
        .fillBuffer(ppll_resources.fragment_stats_buffer->getBuffer(),
                    0u,
                    sizeof(composite_stats))
        .bufferMemoryBarrier(ppll_resources.fragment_alloc_buffer->getBuffer(),
                             gfx::BufferMemoryBarrierType::kTransferToFragmentShader)
        .bufferMemoryBarrier(ppll_resources.fragment_stats_buffer->getBuffer(),
                             gfx::BufferMemoryBarrierType::kTransferToFragmentShader);

    // Set push constants for this command buffer
    cmd_list
        .setPushConstantUInt32(*mark_gpu_data.pipelines[kCaptureFragments],
                               "batchOffset",
                               gfx::ShaderStageBits::kVertex,
                               batch_offset,
                               0u)
        .setPushConstantUInt32(
            *mark_gpu_data.pipelines[kCaptureFragments],
            "tileIndex",
            gfx::ShaderStageBits::kFragment | gfx::ShaderStageBits::kCompute,
            tile_index,
            kTileIndexPushConstantOffset);

    // Draw polygons and capture fragments
    draw_polygons("Poly capture frags",
                  *mark_gpu_data.pipelines[kCaptureFragments],
                  batch_size,
                  batch_offset);

    cmd_list.bufferMemoryBarrier(ppll_resources.fragment_buffer->getBuffer(),
                                 gfx::BufferMemoryBarrierType::kFragmentShaderToCompute);

    // Composite fragments
    cmd_list.pushLabel("Comp fragments 1")
        .dispatchCompute(*mark_gpu_data.pipelines[kCompositeFragments],
                         kDefaultComposite,
                         (tile.w + subgroup_size - 1) / subgroup_size,
                         tile.h,
                         1u)
        .popLabel()
        .flush("Capture and comp", gfx::CommandList::SubmitType::kWaitComplete);

    // Get stats to check for unique ID overflow
    ppll_resources.fragment_stats_buffer->getData(&composite_stats,
                                                  sizeof(composite_stats));
    if constexpr (kPrintPPLLStats) {
      max_unique_ids = std::max(max_unique_ids, composite_stats.max_unique_ids);
      if (composite_stats.overflow_pixel_count) {
        print_stat("  num overflow pixels", composite_stats.overflow_pixel_count);
      }
    }

    //
    // Handle unique ID array overflow
    //
    if (composite_stats.overflow_pixel_count > 0) {
      // Create a new specialization
      // The only upper bound we have is max fragments per pixel so use that
      // only build a new specialization if the old one is non-existent or was too small
      if (ppll_specialization_size_ < max_fragments_per_pixel) {
        mark_gpu_data.pipelines[kCompositeFragments]->createSpecialization(
            kOverflowComposite, &max_fragments_per_pixel, sizeof(uint32_t));
        ppll_specialization_size_ = max_fragments_per_pixel;
        if constexpr (kPrintPPLLStats) {
          print_stat("  new specialization size", ppll_specialization_size_);
        }
      }

      // re-run composite using new pipeline to fill in remaining deeper pixels
      // We only need a memory barrier here since we don't need to read anything
      // back unless printing stats
      cmd_list.pushLabel("Comp fragments 2")
          .dispatchCompute(*mark_gpu_data.pipelines[kCompositeFragments],
                           kOverflowComposite,
                           (tile.w + subgroup_size - 1) / subgroup_size,
                           tile.h,
                           1u)
          .popLabel()
          .imageMemoryBarrier(*ppll_resources.fragment_counts_texture,
                              gfx::ImageMemoryBarrierType::kComputeToFragmentShader);

      if constexpr (kPrintPPLLStats) {
        // get the final max unique ids stat
        cmd_list.flush("Comp fragments 2", gfx::CommandList::SubmitType::kWaitComplete);
        ppll_resources.fragment_stats_buffer->getData(&composite_stats,
                                                      sizeof(PPLLFragmentStats));
        max_unique_ids = std::max(max_unique_ids, composite_stats.max_unique_ids);
      }
    }
  };

  //
  // Capture and composite batches
  //

  // Get batch info
  auto const& poly_draw_batch_info = poly_table->getPolyDrawBatchInfo(gpu_id);
  auto const& num_polys_per_batch = poly_draw_batch_info.num_polys;

  for (auto const tile_index : render_tile_indices) {
    auto const& tile = uniform_tiles[tile_index];
    cmd_list.setRenderArea(tile.x, tile.y, tile.w, tile.h);

    if (do_batch_rendering) {
      uint32_t batch_offset = 0u;
      for (auto batch_size : num_polys_per_batch) {
        process_batch(batch_size, batch_offset, tile, tile_index);
        batch_offset += batch_size;
      }
    } else {
      process_batch(num_polys_to_draw, 0u, tile, tile_index);
      cmd_list.flush("Render batches", gfx::CommandList::SubmitType::kImmediateReturn);
    }
  }

  // restore renderArea to the full image
  cmd_list.setRenderArea(0, 0, render_width, render_height);

  //
  // Ensure all commands submitted and wait
  //
  cmd_list.flush("Render batches", gfx::CommandList::SubmitType::kWaitComplete);

  if constexpr (kPrintPPLLStats) {
    stats_stream << "Render and Composite stats:\n";
    print_stat("  using tiles", do_tile_rendering);
    print_stat("  using batches", do_batch_rendering);
    print_stat("  num batches", do_batch_rendering ? num_polys_per_batch.size() : 0u);
    print_stat("  max unique IDs", max_unique_ids);
  }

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
//   pending commands in Vulkan and OpenGL (via glFinish)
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
          .drawIndirect(*mark_gpu_data.pipelines[kStencil],
                        *vbo,
                        *indvbo_polys,
                        num_poly_fans,
                        poly_fan_start)
          .popLabel()  // stencil
          .nextSubpass();
      cmd_list.pushLabel("cover");
      if (use_ssbo) {
        // set SSBO index base
        cmd_list.setPushConstantUInt32(*mark_gpu_data.pipelines[kCover],
                                       "uSSBOIndexBase",
                                       ShaderStageBits::kVertex,
                                       static_cast<int32_t>(bounds_start));
      }
      cmd_list
          .drawIndirect(*mark_gpu_data.pipelines[kCover],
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
        .drawIndirect(*mark_gpu_data.pipelines[kStencil],
                      *vbo,
                      *indvbo_polys,
                      indvbo_polys->numItems())
        .nextSubpass()
        .drawIndirect(*mark_gpu_data.pipelines[kCover],
                      *vbo,
                      *indvbo_bounds,
                      indvbo_bounds->numItems())
        .endRenderPass()
        .popLabel();
  }
  // Ensure all commands have been submitted
  cmd_list.flush("PolyMark Fill final", gfx::CommandList::SubmitType::kImmediateReturn);

// Vulkan always waits, but OpenGL only calls glFinish when profiling
#if PROFILE_DRAW_LOOP
  device_ctx.getCommandExecutor().waitForCompletion(PROFILE_DRAW_LOOP);
#endif
}

bool PolyMark::draw(const gfx::DeviceContext& device_ctx,
                    const PerGpuData& mark_gpu_data,
                    gfx::Framebuffer& framebuffer,
                    const int accumulator_index) {
  RENDER_LOG_SCOPE_P(device_ctx.getGpuId());
  // NOTE: shader should have been updated before calling this
  CHECK(data_);
  auto const& root_gpu_data = mark_gpu_data.getRootPerGpuData();

  doManualClear(root_gpu_data, accumulator_index, framebuffer);

  auto clock_begin = timer_start();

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

  if constexpr (kPrintPPLLStats) {
    device_ctx.getCommandExecutor().waitForCompletion(true);
    auto const wall_time = timer_stop(clock_begin);

    std::cout << "total time for fill: " << wall_time << "(ms)" << std::endl;
  }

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
        .setPushConstantUInt32(*mark_gpu_data.pipelines[outline_pipeline_index_],
                               "totalNumItems",
                               ShaderStageBits::kVertex,
                               std::max(num_items, 1u));

    auto& render_pass = root_gpu_data.getCommonRenderPass(
        CommonRenderPassType::kAllAttachments, needsMultisampleEnabled());

    cmd_list.beginRenderPass(render_pass, framebuffer)
        .drawIndirect(*mark_gpu_data.pipelines[outline_pipeline_index_],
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
