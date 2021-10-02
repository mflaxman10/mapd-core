#include "QueryRenderer/Marks/PolyMark.h"

#include <regex>

#include "GfxDriver/Commands/CommandList.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Data/QueryPolyDataTable.h"
#include "QueryRenderer/Marks/MarkProjectionShaderPolicy.h"
#include "QueryRenderer/Marks/Utils.h"
#include "QueryRenderer/Projections/Projection.h"
#include "QueryRenderer/Utils/ProfUtils.h"
#include "Shared/scope.h"

#include "Shared/measure.h"

namespace QueryRenderer {

using ::gfx::ShaderBlockLayout;
using ::gfx::ShaderStage;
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
    ,  // lineJoin, do not support scales at first
    miter_limit_(this, "miterLimit", ctx, false) {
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
                            const std::string& ssbo_instance_name) {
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
                                               ssbo_instance_name_p);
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

  ShaderBuilderVector poly_stencil_builders, poly_cover_builders, line_builders;

  bool do_fill = doFill();
  auto& shader_mgr = ctx_.getShaderManager();
  if (do_fill) {
    poly_stencil_builders =
        shader_mgr.createBuilderVector({{"Marks/polyTemplate_stencil.vert"}});

    poly_cover_builders = shader_mgr.createBuilderVector(
        {{"Marks/polyTemplate_cover.vert"}, {"Marks/polyTemplate_cover.frag"}});

    buildShaders(
        poly_stencil_builders, used_fill_props_const_, getFillBlockName(), "polyData");
    buildShaders(
        poly_cover_builders, used_fill_props_const_, getFillBlockName(), "polyData");

    // only cover shaders have these
    buildSubroutineBindings(*poly_cover_builders[0], used_fill_props_const_);
    buildSubroutineBindings(*poly_cover_builders[1], used_fill_props_const_);
    BaseMark::setColorConvertSubroutines(*poly_cover_builders[0], fill_color_);
  }

  bool do_stroke = doStroke();
  if (do_stroke) {
    line_builders = shader_mgr.createBuilderVector({{"Marks/lineTemplate.vert"},
                                                    {"Marks/lineTemplate.frag"},
                                                    {"Marks/lineTemplate.geom"}});

    buildShaders(
        line_builders, used_stroke_props_const_, getStrokeBlockName(), "lineData");
    line_builders[2]->replaceFirstTag("doStrokeAccum", std::to_string(false));

    buildSubroutineBindings(*line_builders[0], used_stroke_props_const_);
    buildSubroutineBindings(*line_builders[1], used_stroke_props_const_);
    BaseMark::setColorConvertSubroutines(*line_builders[0], stroke_color_);
  }

  ctx_.clearMarkShaders(*this);
  if (do_fill) {
    ctx_.buildMarkShaders(*this,
                          MarkGpuResourceSlot::kFill,
                          "PolyMark Stencil",
                          std::move(poly_stencil_builders));
    ctx_.buildMarkShaders(*this,
                          MarkGpuResourceSlot::kFill,
                          "PolyMark Fill",
                          std::move(poly_cover_builders));
  }
  if (do_stroke) {
    ctx_.buildMarkShaders(
        *this, MarkGpuResourceSlot::kStroke, "PolyMark Stroke", std::move(line_builders));
  }

  shader_dirty_ = false;

  // set the props dirty to force a rebind with the new shader
  setPropsDirty();
}

void PolyMark::buildPipelineDescriptors() {
  if (!pipeline_descriptors_[kStencil]) {
    CHECK(!pipeline_descriptors_[kCover]);
    CHECK(!pipeline_descriptors_[kOutline]);
    pipeline_descriptors_[kStencil] = std::make_unique<gfx::PipelineDescriptor>();
    pipeline_descriptors_[kCover] = std::make_unique<gfx::PipelineDescriptor>();
    pipeline_descriptors_[kOutline] = std::make_unique<gfx::PipelineDescriptor>();
    CHECK(pipeline_descriptors_[kStencil]);
    CHECK(pipeline_descriptors_[kCover]);
    CHECK(pipeline_descriptors_[kOutline]);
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
        ShaderStage::kVertex, 0, sizeof(uint32_t));
  }

  //
  // outline
  //

  pipeline_descriptors_[kOutline]->setEnableMultisample(needsMultisampleEnabled());
  pipeline_descriptors_[kOutline]->setEnableDepthTest(true);
  pipeline_descriptors_[kOutline]->clearPushConstantRanges();
  pipeline_descriptors_[kOutline]->insertPushConstantRange(
      ShaderStage::kVertex, 0, sizeof(uint32_t));
}

void PolyMark::buildPipelines(PerGpuData& per_gpu_data) {
  per_gpu_data.destroyPipelines();
  per_gpu_data.pipelines.resize(3);

  if (per_gpu_data.fill_primitive_assemblies.size() &&
      per_gpu_data.fill_primitive_assemblies[0]) {
    CHECK(per_gpu_data.fill_materials.size() && per_gpu_data.fill_materials[0]);

    //
    // stencil
    //

    per_gpu_data.pipelines[kStencil] = per_gpu_data.getResourceManager().createPipeline(
        "PolyMark Stencil",
        pipeline_descriptors_[kStencil].get(),
        per_gpu_data.fill_materials[kStencil].get(),
        per_gpu_data.fill_primitive_assemblies[kStencil].get());
    per_gpu_data.pipelines[kStencil]->create(
        per_gpu_data.getRootPerGpuData().getCommonRenderPass(
            CommonRenderPassType::kDepthStencilThenAll, needsMultisampleEnabled()));

    //
    // cover
    //

    per_gpu_data.pipelines[kCover] = per_gpu_data.getResourceManager().createPipeline(
        "PolyMark Cover",
        pipeline_descriptors_[kCover].get(),
        per_gpu_data.fill_materials[kCover].get(),
        per_gpu_data.fill_primitive_assemblies[kCover].get());
    per_gpu_data.pipelines[kCover]->create(
        per_gpu_data.getRootPerGpuData().getCommonRenderPass(
            CommonRenderPassType::kDepthStencilThenAll, needsMultisampleEnabled()));
  }

  if (per_gpu_data.stroke_primitive_assemblies.size() &&
      per_gpu_data.stroke_primitive_assemblies[0]) {
    CHECK(per_gpu_data.stroke_materials.size() && per_gpu_data.stroke_materials[0]);

    //
    // outline
    //

    per_gpu_data.pipelines[kOutline] = per_gpu_data.getResourceManager().createPipeline(
        "PolyMark Outline",
        pipeline_descriptors_[kOutline].get(),
        per_gpu_data.stroke_materials[0].get(),
        per_gpu_data.stroke_primitive_assemblies[0].get());
    per_gpu_data.pipelines[kOutline]->create(
        per_gpu_data.getRootPerGpuData().getCommonRenderPass(
            CommonRenderPassType::kAllAttachments, needsMultisampleEnabled()));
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
  gfx::PrimitiveAssemblyAttrInfo attr_info_stencil, attr_info_cover;
  buildAttrMap(gpu_data.getGpuId(),
               prop_buf_loc_state_.vbo_props,
               *gpu_data.fill_materials[kStencil],
               attr_info_stencil);
  buildAttrMap(gpu_data.getGpuId(),
               prop_buf_loc_state_.vbo_props,
               *gpu_data.fill_materials[kCover],
               attr_info_cover);
  gpu_data.fill_primitive_assemblies.push_back(
      gpu_data.getResourceManager().createPrimitiveAssembly(
          "PolyMark (Fill, Stencil)",
          gfx::PrimitiveTopology::kTriangleFan,
          *gpu_data.fill_materials[kStencil],
          attr_info_stencil,
          nullptr));
  gpu_data.fill_primitive_assemblies.push_back(
      gpu_data.getResourceManager().createPrimitiveAssembly(
          "PolyMark (Fill, Cover)",
          gfx::PrimitiveTopology::kTriangleFan,
          *gpu_data.fill_materials[kCover],
          attr_info_cover,
          nullptr));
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
    auto& stencil_material = *gpu_data.fill_materials[kStencil];
    stencil_material.clearResourceBindingCache();
    setUniformAttributes(stencil_material, used_fill_props_const_, true);

    auto& cover_material = *gpu_data.fill_materials[kCover];
    cover_material.clearResourceBindingCache();
    setUniformAttributes(cover_material, used_fill_props_const_, false);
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
  if (!gpu_data.stroke_materials.empty()) {
    auto& stroke_material = *gpu_data.stroke_materials[0];
    stroke_material.clearResourceBindingCache();
    setUniformAttributes(stroke_material, used_stroke_props_const_, false);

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
                                    const bool is_stencil_pass) {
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

  BaseMark::setProjectionUniformAttributes(active_material);

  active_material.setUniformAttribute("uViewProjMatrix",
                                      ctx_.getViewProjMatrix().getDataArrayRef());
  if (hasProjection()) {
    active_material.setViewportAttributes(0, 0, ctx_.getWidth(), ctx_.getHeight());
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

// Enable draw loop timing
// - Enable timer code and printing of results to stdout
// - Disable stroke pass
// - Call waitForCompletion before and after the draw loop which will wait on all
//   pending commands in Vulkan and OpenGL (via glFinish)
#define PROFILE_DRAW_LOOP 0

bool PolyMark::draw(const gfx::DeviceContext& device_ctx,
                    const PerGpuData& mark_gpu_data,
                    gfx::Framebuffer& framebuffer,
                    const int accumulator_index) {
  RENDER_LOG_SCOPE_P(device_ctx.getGpuId());
  // NOTE: shader should have been updated before calling this
  CHECK(data_);
  auto poly_table = std::dynamic_pointer_cast<BaseQueryPolyDataTable>(data_);
  CHECK(poly_table);

  for (auto& fm : mark_gpu_data.fill_materials) {
    fm->updateDescriptorSets();
  }
  for (auto& sm : mark_gpu_data.stroke_materials) {
    sm->updateDescriptorSets();
  }

  auto const& root_gpu_data = mark_gpu_data.getRootPerGpuData();
  auto& cmd_list = root_gpu_data.getCommandList();

  doManualClear(root_gpu_data, accumulator_index, framebuffer);

#if PROFILE_DRAW_LOOP == 1
  device_ctx.getCommandExecutor().waitForCompletion(true);

  auto clock_begin = timer_start();
  int total_bounds = 0;
  int total_poly_fans = 0;
  int total_ds_passes = 0;
#endif  // PROFILE_DRAW_LOOP

  if (!mark_gpu_data.fill_materials.empty()) {
    CHECK(!mark_gpu_data.fill_primitive_assemblies.empty());
    auto const gpu_id = device_ctx.getGpuId();
    auto const* vbo = mark_gpu_data.fill_primitive_assemblies[0]->getVertexBuffer();
    CHECK(vbo);
    auto const* indvbo_polys = poly_table->getIndirectDrawVertexBuffer_polys(gpu_id);
    CHECK(indvbo_polys);
    auto const* indvbo_bounds = poly_table->getIndirectDrawVertexBuffer_bounds(gpu_id);
    CHECK(indvbo_bounds);

    auto const& rows_and_polys_per_render_group =
        poly_table->getRowsAndPolysPerRenderGroup(gpu_id);

    auto const num_polys = indvbo_bounds->numItems();
    // TODO(scb) use push constant [BE-5366]
    mark_gpu_data.fill_materials[kCover]->setUniformAttribute(
        "totalNumPolys", std::max(1u, static_cast<uint32_t>(num_polys)));

    auto& ds_render_pass = root_gpu_data.getCommonRenderPass(
        CommonRenderPassType::kDepthStencilThenAll, needsMultisampleEnabled());
    auto& ds_framebuffer = root_gpu_data.getFramebufferForCommonRenderPass(
        CommonRenderPassType::kDepthStencilThenAll, needsMultisampleEnabled());

    // do we have any render groups?
    if (rows_and_polys_per_render_group.size()) {
      cmd_list.pushLabel("Poly rgroups fill");
      //
      // stencil-then-cover each render group in turn
      //
#if PROFILE_DRAW_LOOP
      total_ds_passes += rows_and_polys_per_render_group.size();
#endif  // PROFILE_DRAW_LOOP
      int poly_fan_start = 0, bounds_start = 0;
      const bool use_ssbo = prop_buf_loc_state_.ssbo_props.size() > 0u;
      for (auto const& rp : rows_and_polys_per_render_group) {
        // how many polys and bounds in this group
        int num_bounds = rp.second.first;
        int num_poly_fans = rp.second.second;
        CHECK_GE(num_bounds, 1);
        CHECK_GE(num_poly_fans, 1);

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
                                         ShaderStage::kVertex,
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
      // Render all the polys and bounds in one pass this may result in overlap artifacts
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
  }

  // Ensure all commands have been submitted
  cmd_list.flush("PolyMark Fill final", gfx::CommandList::SubmitType::kImmediateReturn);

// Vulkan always waits, but OpenGL only calls glFinish when profiling
#if PROFILE_DRAW_LOOP
  device_ctx.getCommandExecutor().waitForCompletion(PROFILE_DRAW_LOOP);
#endif

  // now draw outlines
#if PROFILE_DRAW_LOOP == 0
  if (!mark_gpu_data.stroke_materials.empty()) {
    // reset the ubo to null and re-grab if there are stroke-related props in it
    CHECK(!mark_gpu_data.stroke_primitive_assemblies.empty());

    auto const gpu_id = device_ctx.getGpuId();
    auto* vbo = mark_gpu_data.stroke_primitive_assemblies[0]->getVertexBuffer();
    CHECK(vbo);
    auto* indvbo_lines = poly_table->getIndirectDrawVertexBuffer_lines(gpu_id);
    CHECK(indvbo_lines);

    auto const num_items = indvbo_lines->numItems();
    cmd_list.pushLabel("Poly stroke")
        .setPushConstantUInt32(*mark_gpu_data.pipelines[kOutline],
                               "totalNumItems",
                               ShaderStage::kVertex,
                               std::max(num_items, 1u));

    auto& render_pass = root_gpu_data.getCommonRenderPass(
        CommonRenderPassType::kAllAttachments, needsMultisampleEnabled());

    cmd_list.beginRenderPass(render_pass, framebuffer)
        .drawIndirect(*mark_gpu_data.pipelines[kOutline], *vbo, *indvbo_lines, num_items)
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
