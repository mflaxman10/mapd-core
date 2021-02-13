#include "QueryRenderer/Marks/LineMark.h"

#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Data/QueryLineDataTable.h"
#include "QueryRenderer/Marks/MarkProjectionShaderPolicy.h"
#include "QueryRenderer/Marks/Utils.h"
#include "QueryRenderer/Projections/Projection.h"
#include "Shared/scope.h"

#define USE_NEW_LINE_SHADERS 0

namespace QueryRenderer {

using ::gfx::ShaderStage;
using ShaderBuilder = ::gfx::ShaderManager::Builder;
using ::gfx::ShaderBlockLayout;

namespace {
inline std::string getLineBlockName() {
  return "LineData";
}
}  // namespace

LineMark::LineMark(const JSONLocation& obj_loc, QueryRendererContext& ctx)
    : BaseMark(GeomType::kLines, ctx, obj_loc, DataOutputFormat::kLines, true)
    , stroke_color_(this, "strokeColor", ctx, true, true)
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
  used_props_ = {&x_,
                 &y_,
                 &opacity_,
                 &stroke_color_,
                 &stroke_width_,
                 &stroke_opacity_,
                 &line_join_,
                 &miter_limit_};

  // TODO(scb): move to id management to BaseMark
  used_props_const_.insert(used_props_.begin(), used_props_.end());
  initPropertiesFromJSONObj(obj_loc, true, true);
  initTransformsFromJSONObj(obj_loc, getCoordProps());
  initGpuResources(ctx_, true);
  json_path_ = obj_loc.getPathRef();
  updateShader();
}

LineMark::~LineMark() {}

BaseRenderPropertyConstSet LineMark::getUsedProps() const {
  return used_props_const_;
}

void LineMark::initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                         const bool data_changed,
                                         const bool init) {
  auto const prop_loc = obj_loc.getMember(JSONSchema_v1::Marks::kPropertiesProp);
  RUNTIME_EX_ASSERT(
      prop_loc.isValid(),
      RapidJSONUtils::createJsonParseError(
          prop_loc,
          "Line mark objects must have a \"" +
              std::string(JSONSchema_v1::Marks::kPropertiesProp) + "\" property."));

  auto prev_path = properties_json_path_;
  properties_json_path_ = prop_loc.getPathRef();
  if (!ctx_.isJSONCacheUpToDate(prev_path, prop_loc) || data_changed || init) {
    RUNTIME_EX_ASSERT(prop_loc.isObject(),
                      RapidJSONUtils::createJsonParseError(
                          prop_loc, "Property must be a json object."));

    auto const obj_num_check = BaseMark::validateNumPropFunc(*this);
    auto const obj_color_check = BaseMark::validateColorPropFunc(*this);
    auto const obj_enum_check = BaseMark::validateEnumPropFunc(*this);
    auto const init_prop_func = [this, data_changed](auto const& prop_loc,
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
              "\"" + x_.getName() + "\" mark property must exist for line marks."));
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
              "\"" + y_.getName() + "\" mark property must exist for line marks."));
        });

    init_prop_func(prop_loc,
                   &opacity_,
                   obj_num_check,
                   nullptr,
                   nullptr,
                   nullptr,
                   [this](const JSONLocation&) { opacity_.initializeValue(1.0f); });

    init_prop_func(prop_loc,
                   &stroke_width_,
                   obj_num_check,
                   nullptr,
                   nullptr,
                   nullptr,
                   [this](const JSONLocation&) { stroke_width_.initializeValue(0); });

    init_prop_func(
        prop_loc,
        &stroke_opacity_,
        obj_num_check,
        nullptr,
        nullptr,
        nullptr,
        [this](const JSONLocation&) { stroke_opacity_.initializeValue(1.0f); });

    // validate the opacities with accumulation rendering
    // opacity/strokeOpacity must be a uniform set to 1.0 if accumulation
    // is activated on the strokeColor
    // TODO(croot): use opacity as a weight when accumulating
    // NOTE: as of 02/22/2018, accumulation rendering has not been activated
    // for lines, but leaving the following check preemptively.
    // TODO(scb): Boilerplate to move into scale builder validation
    auto const& stroke_color_scale = stroke_color_.getScaleReference();
    RUNTIME_EX_ASSERT(
        !stroke_color_scale ||
            stroke_color_scale->getAccumulatorType() == AccumulatorType::kUndefined ||
            (!opacity_.isDataDriven() && opacity_.getUniformValue() >= 1.0f &&
             !stroke_opacity_.isDataDriven() &&
             stroke_opacity_.getUniformValue() >= 1.0f),
        RapidJSONUtils::createJsonParseError(
            prop_loc,
            "Color property \"" + stroke_color_.getName() +
                "\" is referencing an accumulator scale. The \"" + opacity_.getName() +
                "\" and \"" + stroke_opacity_.getName() +
                "\" properties need to be explicitly set to 1 (without a scale "
                "reference) or removed "
                "from the vega. Opacities < 1 are currently unsupported with "
                "accumulation rendering."));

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

    auto const prev_stroke_color_type = stroke_color_.getColorType();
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

    if (stroke_color_.getColorType() != prev_stroke_color_type) {
      setShaderDirty();
    }

    initIds(data_changed);

    if (init || data_changed) {
      updateProps(getUsedProps());
    }
  }
}

void LineMark::buildShaders(ShaderBuilderVector& builders,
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

  // setup the geom shader for potential accumulation rendering
  builders[2]->replaceFirstTag("doStrokeAccum",
                               std::to_string(stroke_color_.hasAccumulator()));

  // Inject all the remaining code
  BaseMark::insertPropertyCodeInShaderBuilders(builders,
                                               props,
                                               MarkProjectionShaderPolicy({&x_, &y_}),
                                               &ssbo_name,
                                               &ssbo_instance_name);
}

void LineMark::dataRefUpdateCB(RefEventType ref_event_type, const RefObjShPtr& ref_obj) {
  if (!shader_dirty_ && per_gpu_data_.size() &&
      (ref_event_type == RefEventType::kUpdate ||
       ref_event_type == RefEventType::kReplace)) {
    auto data = std::dynamic_pointer_cast<BaseQueryDataTableSQLJSON>(ref_obj);
    if (data) {
      if (data->hasLayoutChanged(QDTLayoutChangedFlags::kSsboContents)) {
        setShaderDirty();
      }
    }
  }
}

bool LineMark::doStroke() {
  return (stroke_width_.isDataDriven() || stroke_width_.getUniformValue() > 0) &&
         (stroke_color_.isDataDriven() ||
          stroke_color_.getUniformValue().opacity() > 0) &&
         (stroke_opacity_.isDataDriven() || stroke_opacity_.getUniformValue() > 0) &&
         (opacity_.isDataDriven() || opacity_.getUniformValue() > 0);
}

void LineMark::updateShader() {
  RENDER_LOG_SCOPE();
  if (!shader_dirty_ || !per_gpu_data_.size() || is_empty_ ||
      !ctx_.isReadyForRender(*this)) {
    // early out
    RENDER_LOG() << "nothing to do";
    return;
  }
  RENDER_LOG() << "building shaders";

  // TODO(scb): If stroke is disabled the Mark should be skipped entirely. We need to add
  // an API to allow the renderer to check if a Mark should be processed at all. We may
  // also want to log the reason behind a Mark not rendering if it exists in the Vega as
  // a debugging tool for users.
  bool do_stroke = doStroke();
  auto& shader_mgr = ctx_.getShaderManager();
  if (do_stroke) {
#if USE_NEW_LINE_SHADERS
    auto builders = shader_mgr.createBuilderVector({{"Marks/lineTemplate_new.vert"},
                                                    {"Marks/lineTemplate_new.frag"},
                                                    {"Marks/lineTemplate_new.geom"}});
#else
    auto builders = shader_mgr.createBuilderVector({{"Marks/lineTemplate.vert"},
                                                    {"Marks/lineTemplate.frag"},
                                                    {"Marks/lineTemplate.geom"}});
#endif
    buildShaders(builders, used_props_const_, getLineBlockName(), "lineData");

    // Line only has subroutines in the vertex and fragment shaders
    buildSubroutineBindings(*builders[0]);
    buildSubroutineBindings(*builders[1]);

    ctx_.clearMarkShaders(*this);
    ctx_.buildMarkShaders(
        *this, MarkGpuResourceSlot::kStroke, "LineMark Stroke", std::move(builders));
  }

  // TODO(croot): should check the shader block layout attached
  // to the uniform buffer with that in the shader when the GLShader
  // is fixed to parse the shader code to add uniform interface block
  // attrs in the order they're defined in the shader because there
  // doesn't seem to be an opengl api to get those in order.

  // TODO(croot): should I make make the current thread
  // have an inactive renderer?

  shader_dirty_ = false;

  // set the props dirty to force a rebind with the new shader
  setPropsDirty();
}

void LineMark::buildPipelineDescriptors() {
  if (!pipeline_descriptor_) {
    pipeline_descriptor_ = std::make_unique<gfx::PipelineDescriptor>();
    CHECK(pipeline_descriptor_);
  }

  pipeline_descriptor_->setEnableMultisample(needsMultisampleEnabled());
  pipeline_descriptor_->clearPushConstantRanges();
  pipeline_descriptor_->insertPushConstantRange(
      ShaderStage::kVertex, 0, sizeof(uint32_t));
}

void LineMark::buildPipelines(PerGpuData& per_gpu_data) {
  CHECK(per_gpu_data.stroke_primitive_assemblies.size());
  CHECK(per_gpu_data.stroke_primitive_assemblies[0]);
  CHECK(per_gpu_data.stroke_materials.size());
  CHECK(per_gpu_data.stroke_materials[0]);

  per_gpu_data.destroyPipelines();

  per_gpu_data.pipelines.push_back(per_gpu_data.getResourceManager().createPipeline(
      "LineMark Stroke",
      pipeline_descriptor_.get(),
      per_gpu_data.stroke_materials[0].get(),
      per_gpu_data.stroke_primitive_assemblies[0].get()));
  per_gpu_data.pipelines[0]->create(per_gpu_data.getRootPerGpuData().getCommonRenderPass(
      CommonRenderPassType::kAllAttachments));
}

void LineMark::buildPrimitiveAssemblyData(const GpuId& gpu_id,
                                          const BaseRenderPropertyConstSet& vbo_props,
                                          const QueryDataTableShPtr& data,
                                          gfx::Material& active_material,
                                          gfx::PrimitiveAssemblyAttrInfo& attr_info,
                                          const gfx::IndexBuffer*& ibo) {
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
                        "Invalid line mark. The sizes of the vertex buffer attributes do "
                        "not match for gpuId " +
                            std::to_string(gpu_id) + ". " + std::to_string(vbo_size) +
                            "!=" + std::to_string(prop_size));
    }
    prop->addToPrimitiveAssemblyAttrInfo(gpu_id, attr_info);
  }

  CHECK(data);
  QueryLineDataTableShPtr line_table =
      std::dynamic_pointer_cast<BaseQueryLineDataTable>(data);
  CHECK(line_table);
  ibo = line_table->getIndexBuffer(gpu_id);
}

void LineMark::buildStrokePrimitiveAssemblies(PerGpuData& gpu_data) {
  CHECK(!gpu_data.stroke_materials.empty());
  gfx::PrimitiveAssemblyAttrInfo attr_info;
  const gfx::IndexBuffer* ibo = nullptr;
  buildPrimitiveAssemblyData(gpu_data.getGpuId(),
                             prop_buf_loc_state_.vbo_props,
                             data_,
                             *gpu_data.stroke_materials[0],
                             attr_info,
                             ibo);
  gpu_data.stroke_primitive_assemblies.clear();
  gpu_data.stroke_primitive_assemblies.push_back(
      gpu_data.getResourceManager().createPrimitiveAssembly(
          "LineMark",
          gfx::PrimitiveTopology::kLineStripAdjacency,
          *gpu_data.stroke_materials[0],
          attr_info,
          ibo));
}

void LineMark::buildSubroutineBindings(ShaderBuilder& builder) {
  for (auto const* prop : prop_buf_loc_state_.vbo_props) {
    if (used_props_const_.find(prop) != used_props_const_.end()) {
      auto const& scale_ref = prop->getScaleReference();
      if (scale_ref != nullptr) {
        scale_ref->buildSubroutineBindings(builder, "_" + prop->getName());
      }
    }
  }

  for (auto const* prop : prop_buf_loc_state_.ssbo_props) {
    if (used_props_const_.find(prop) != used_props_const_.end()) {
      auto const& scale_ref = prop->getScaleReference();
      if (scale_ref != nullptr) {
        scale_ref->buildSubroutineBindings(builder, "_" + prop->getName());
      }
    }
  }

  for (auto const* prop : prop_buf_loc_state_.uniform_props) {
    auto const& scale_ref = prop->getScaleReference();
    if (scale_ref != nullptr) {
      scale_ref->buildSubroutineBindings(builder, "_" + prop->getName());
    }
  }
  BaseMark::setColorConvertSubroutines(builder, stroke_color_);
}

void LineMark::setUniformAttributes(PerGpuData& gpu_data) {
  RENDER_LOG_SCOPE();
  auto& active_material = *gpu_data.stroke_materials[0];
  auto const& props = used_props_const_;
  active_material.clearResourceBindingCache();

  for (auto const* prop : prop_buf_loc_state_.vbo_props) {
    if (props.find(prop) != props.end() &&
        active_material.hasVertexAttribute(prop->getName())) {
      auto const& scale_ref = prop->getScaleReference();
      if (scale_ref != nullptr) {
        scale_ref->bindUniforms(active_material, "_" + prop->getName());
      }
    }
  }

  for (auto const* prop : prop_buf_loc_state_.ssbo_props) {
    if (props.find(prop) != props.end()) {
      auto const& scale_ref = prop->getScaleReference();
      if (scale_ref != nullptr) {
        scale_ref->bindUniforms(active_material, "_" + prop->getName());
      }
    }
  }

  for (auto const* prop : prop_buf_loc_state_.uniform_props) {
    auto const& scale_ref = prop->getScaleReference();
    if (scale_ref != nullptr) {
      scale_ref->bindUniforms(active_material, "_" + prop->getName());
    }

    prop->setUniformAttribute(active_material, prop->getName());
  }

  for (auto const* prop : prop_buf_loc_state_.decimal_props) {
    if (props.find(prop) != props.end()) {
      prop->setDecimalScaleUniformAttribute(active_material);
    }
  }

  BaseMark::bindIDPropUniformAttributes(active_material);
  BaseMark::setProjectionUniformAttributes(active_material);

  if (prop_buf_loc_state_.ssbo_props.size()) {
    // the same ssbo should be used for all ssbo props,
    // so only need to grab from first one
    auto* ssbo = (*prop_buf_loc_state_.ssbo_props.begin())
                     ->getSsboPtr(gpu_data.getGpuId())
                     ->getShaderStorageBufferPtr();
    CHECK(ssbo);

    active_material.setUniformAttribute("uSSBOIndexBase", static_cast<int32_t>(0));
    active_material.bindShaderStorageBufferToBlock(getLineBlockName(), ssbo);
  }

  active_material.setUniformAttribute("uViewProjMatrix",
                                      ctx_.getViewProjMatrix().getDataArrayRef());
  // set the viewport in the shader, the viewport is
  // needed to do screen-space line widths
  active_material.setViewportAttributes(0, 0, ctx_.getWidth(), ctx_.getHeight());
}

void LineMark::updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                                const std::set<GpuId>& used_gpus,
                                                const std::set<GpuId>& unused_gpus) {
  for (auto const& prop : used_props_) {
    prop->initGpuResources(ctx, used_gpus, unused_gpus);
  }
}

bool LineMark::draw(const gfx::DeviceContext& device_ctx,
                    const PerGpuData& mark_gpu_data,
                    gfx::Framebuffer& framebuffer) {
  RENDER_LOG_SCOPE_P(device_ctx.getGpuId());
  // NOTE: shader should have been updated before calling this
  CHECK(data_);
  QueryLineDataTableShPtr line_table =
      std::dynamic_pointer_cast<BaseQueryLineDataTable>(data_);
  CHECK(line_table);

  // draw lines
  if (mark_gpu_data.stroke_materials.empty()) {
    return true;
  }
  CHECK(!mark_gpu_data.stroke_primitive_assemblies.empty());

  auto const& root_gpu_data = mark_gpu_data.getRootPerGpuData();
  auto& primitive_assembly = mark_gpu_data.stroke_primitive_assemblies[0];
  mark_gpu_data.stroke_materials[0]->updateDescriptorSets();

  auto& cmd_list = root_gpu_data.getCommandList();
  auto const gpu_id = device_ctx.getGpuId();

  auto const* vbo = primitive_assembly->getVertexBuffer();
  CHECK(vbo);

  auto const* indibo = line_table->getIndirectDrawIndexBuffer(gpu_id);
  if (indibo) {
    auto const* ibo = primitive_assembly->getIndexBuffer();
    CHECK(ibo);
    auto const num_items = indibo->numItems();
    cmd_list.setPushConstantUInt32(*mark_gpu_data.pipelines[0],
                                   "totalNumItems",
                                   ShaderStage::kVertex,
                                   std::max(num_items, 1u));
    cmd_list
        .beginRenderPass(
            root_gpu_data.getCommonRenderPass(CommonRenderPassType::kAllAttachments),
            framebuffer)
        .drawIndirectIndexed(*mark_gpu_data.pipelines[0], *vbo, *ibo, *indibo, num_items)
        .endRenderPass()
        .flush();
  } else {
    auto const* indvbo = line_table->getIndirectDrawVertexBuffer(gpu_id);
    CHECK(indvbo);
    auto const num_items = indvbo->numItems();
    cmd_list.setPushConstantUInt32(*mark_gpu_data.pipelines[0],
                                   "totalNumItems",
                                   ShaderStage::kVertex,
                                   std::max(num_items, 1u));
    cmd_list
        .beginRenderPass(
            root_gpu_data.getCommonRenderPass(CommonRenderPassType::kAllAttachments),
            framebuffer)
        .drawIndirect(*mark_gpu_data.pipelines[0], *vbo, *indvbo, num_items)
        .endRenderPass()
        .flush();
  }

  return true;
}

LineMark::operator std::string() const {
  return "LineMark " + std::string(ctx_.getRenderSession());
}
};  // namespace QueryRenderer
