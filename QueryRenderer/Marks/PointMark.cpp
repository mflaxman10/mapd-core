#include "QueryRenderer/Marks/PointMark.h"

#include <boost/algorithm/string/regex.hpp>
#include <boost/algorithm/string/replace.hpp>

#include "GfxDriver/Commands/CommandList.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Data/QueryDataTable.h"
#include "QueryRenderer/Marks/MarkProjectionShaderPolicy.h"
#include "QueryRenderer/Marks/Utils.h"
#include "QueryRenderer/Projections/Projection.h"
#include "QueryRenderer/Scales/BaseScaleRef.h"
#include "Shared/scope.h"

// NOTE: Validation layers must be disabled or set to non-fatal to test device lost
#define DO_DEVICE_LOST_TEST 0

namespace QueryRenderer {

using ::gfx::ShaderStage;
using ShaderBuilder = ::gfx::ShaderManager::Builder;

PointMark::PointMark(const JSONLocation& obj_loc, QueryRendererContext& ctx)
    : BaseMark(GeomType::kPoints, ctx, obj_loc, DataOutputFormat::kRows, false)
    , size_{this, "size", ctx}
    , fill_color_{this, "fillColor", ctx}
    , fill_opacity_{this, "fillOpacity", ctx, true, false} {
  used_props_ = {&x_, &y_, &size_, &opacity_, &fill_color_, &fill_opacity_};

  used_props_const_.insert(used_props_.begin(), used_props_.end());
  initPropertiesFromJSONObj(obj_loc, true, true);
  initTransformsFromJSONObj(obj_loc, getCoordProps());
  json_path_ = obj_loc.getPathRef();
}

PointMark::~PointMark() {}

BaseRenderPropertyConstSet PointMark::getUsedProps() const {
  return used_props_const_;
}

bool PointMark::doFill() const {
  return (fill_color_.isDataDriven() || fill_color_.getUniformValue().opacity() > 0) &&
         (fill_opacity_.isDataDriven() || fill_opacity_.getUniformValue() > 0) &&
         (opacity_.isDataDriven() || opacity_.getUniformValue() > 0);
}

void PointMark::initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                          const bool data_changed,
                                          const bool init) {
  RENDER_LOG_SCOPE() << " data_changed: " << data_changed << "  init: " << init;
  auto const prop_loc = obj_loc.getMember(JSONSchema_v1::Marks::kPropertiesProp);
  RUNTIME_EX_ASSERT(prop_loc.isValid() && prop_loc.isObject(),
                    RapidJSONUtils::createJsonParseError(
                        prop_loc.isValid() ? prop_loc : obj_loc,
                        "Mark objects must have a \"" +
                            std::string(JSONSchema_v1::Marks::kPropertiesProp) +
                            "\" property and it must be a JSON object."));

  auto prev_path = properties_json_path_;
  properties_json_path_ = prop_loc.getPathRef();
  if (!ctx_.isJSONCacheUpToDate(prev_path, prop_loc) || data_changed || init) {
    auto const obj_num_check = BaseMark::validateNumPropFunc(*this);
    auto const obj_color_check = BaseMark::validateColorPropFunc(*this);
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
              "\"" + x_.getName() + "\" mark property must exist for point marks."));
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
              "\"" + y_.getName() + "\" mark property must exist for point marks."));
        });

    init_prop_func(
        prop_loc,
        &size_,
        obj_num_check,
        nullptr,
        nullptr,
        nullptr,
        [this, &prop_loc](const JSONLocation&) {
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              prop_loc,
              "\"" + size_.getName() + "\" mark property must exist for point marks."));
        });

    auto const prev_fill_color_type = fill_color_.getColorType();
    init_prop_func(prop_loc,
                   &fill_color_,
                   obj_color_check,
                   nullptr,
                   nullptr,
                   nullptr,
                   [this, &prop_loc](const JSONLocation&) {
                     THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
                         prop_loc,
                         "\"" + fill_color_.getName() +
                             "\" mark property must exist for point marks."));
                   });

    // TODO(scb): the vertex shader ends up multiplying the opacities together and storing
    // them in fColor.a which is necessary to allow scales to be bound. Shader code could
    // be simplified in cases where opacities are uniform, since we could just premultiply
    // all the values and feed the final opacity in fillColor.a. I'm not sure if this
    // optimization is worth worrying about.
    init_prop_func(prop_loc,
                   &opacity_,
                   obj_num_check,
                   nullptr,
                   nullptr,
                   nullptr,
                   [this](const JSONLocation&) { opacity_.initializeValue(1.0f); });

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
    auto const& fill_color_scale = fill_color_.getScaleReference();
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

    initIds(data_changed);

    if (fill_color_.getColorType() != prev_fill_color_type) {
      setShaderDirty();
    }

    if (init || data_changed) {
      updateProps(getUsedProps());
    }

    updateVisibility(doFill());
  }
}

void PointMark::updateShader() {
  RENDER_LOG_SCOPE() << "building glsl shaders";

  auto& shader_mgr = ctx_.getShaderManager();

  auto builders = shader_mgr.createBuilderVector(
      {{"Marks/pointTemplate.vert"}, {"Marks/pointTemplate.frag"}});

  BaseMark::setKeyInShaderBuilder(*builders[0]);

  // Set multisampling flag
  // controls use of gl_SamplePosition
  builders[0]->replaceFirstTag("isMultiSampling",
                               std::to_string(needsMultisampleEnabled()));
  builders[1]->replaceFirstTag("isMultiSampling",
                               std::to_string(needsMultisampleEnabled()));

  builders[1]->replaceFirstTag("doDeviceLostTestLoop",
                               std::to_string(DO_DEVICE_LOST_TEST));

  for (auto const* prop : prop_buf_loc_state_.vbo_props) {
    auto const& scale_ref = prop->getScaleReference();
    if (scale_ref != nullptr) {
      for (auto& builder : builders) {
        scale_ref->buildSubroutineBindings(*builder, "_" + prop->getName());
      }
    }
  }

  for (auto const* prop : prop_buf_loc_state_.uniform_props) {
    auto const& scale_ref = prop->getScaleReference();
    if (scale_ref != nullptr) {
      for (auto& builder : builders) {
        scale_ref->buildSubroutineBindings(*builder, "_" + prop->getName());
      }
    }
  }

  // Inject scale code as needed and handle projections
  BaseMark::insertPropertyCodeInShaderBuilders(
      builders, used_props_const_, MarkProjectionShaderPolicy({&x_, &y_}));

  BaseMark::setColorConvertSubroutines(*builders[0], fill_color_);

  ctx_.clearMarkShaders(*this);
  ctx_.buildMarkShaders(
      *this, MarkGpuResourceSlot::kFill, "PointMark Fill", std::move(builders));
  shader_dirty_ = false;

  // set the props and pipeline dirty to force a rebind with the new shader
  setPropsDirty();
  setPipelinesDirty();
}

void PointMark::buildPipelineDescriptors() {
  if (!pipeline_descriptor_) {
    pipeline_descriptor_ = std::make_unique<gfx::PipelineDescriptor>();
    CHECK(pipeline_descriptor_);
  }

  pipeline_descriptor_->setEnableProgramPointSize(true);
  pipeline_descriptor_->setEnableMultisample(needsMultisampleEnabled());
}

void PointMark::buildPipelines(PerGpuData& per_gpu_data) {
  CHECK(per_gpu_data.fill_primitive_assemblies.size());
  CHECK(per_gpu_data.fill_primitive_assemblies[0]);
  CHECK(per_gpu_data.fill_materials.size());
  CHECK(per_gpu_data.fill_materials[0]);

  per_gpu_data.destroyPipelines();
  per_gpu_data.pipelines.push_back(per_gpu_data.getResourceManager().createPipeline(
      "PointMark Fill",
      pipeline_descriptor_.get(),
      per_gpu_data.fill_materials[0].get(),
      per_gpu_data.fill_primitive_assemblies[0].get()));
  CHECK(per_gpu_data.pipelines[0]);

  per_gpu_data.pipelines[0]->create(per_gpu_data.getRootPerGpuData().getCommonRenderPass(
      CommonRenderPassType::kAllAttachments, needsMultisampleEnabled()));
}

void PointMark::buildFillPrimitiveAssemblies(PerGpuData& gpu_data) {
  CHECK(!gpu_data.fill_materials.empty());

  gfx::PrimitiveAssemblyAttrInfo attr_info;
  int attr_count = 0;
  int vbo_size = 0;
  int prop_size = 0;
  for (auto const* prop : prop_buf_loc_state_.vbo_props) {
    if (!gpu_data.fill_materials[0]->hasVertexAttribute(prop->getName())) {
      continue;
    }
    attr_count++;
    auto gpu_id = gpu_data.getGpuId();
    prop_size = prop->size(gpu_id);
    if (attr_count == 1) {
      vbo_size = prop_size;
    } else {
      RUNTIME_EX_ASSERT(prop_size == vbo_size,
                        std::string(*this) +
                            ": Invalid point mark. The sizes of the vertex buffer "
                            "attributes do not match for gpuId " +
                            std::to_string(gpu_id) + ". " + std::to_string(vbo_size) +
                            "!=" + std::to_string(prop_size));
    }
    prop->addToPrimitiveAssemblyAttrInfo(gpu_id, attr_info);
  }

  gpu_data.fill_primitive_assemblies.clear();
  gpu_data.fill_primitive_assemblies.push_back(
      gpu_data.getResourceManager().createPrimitiveAssembly(
          "PointMark",
          gfx::PrimitiveTopology::kPointList,
          *gpu_data.fill_materials[0],
          attr_info));
}

void PointMark::setUniformAttributes(PerGpuData& gpu_data) {
  RENDER_LOG_SCOPE();
  auto& material = *gpu_data.fill_materials[0];
  material.clearResourceBindingCache();

  BaseMark::bindKeyPropUniformAttributes(material);

  for (auto const* prop : prop_buf_loc_state_.vbo_props) {
    auto const& scale_ref = prop->getScaleReference();
    if (scale_ref != nullptr) {
      scale_ref->bindUniforms(material, "_" + prop->getName());
    }
  }

  for (auto const* prop : prop_buf_loc_state_.uniform_props) {
    auto const& scale_ref = prop->getScaleReference();
    if (scale_ref != nullptr) {
      scale_ref->bindUniforms(material, "_" + prop->getName());
    }

    prop->setUniformAttribute(material, prop->getName());
  }

  for (auto const* prop : prop_buf_loc_state_.decimal_props) {
    prop->setDecimalScaleUniformAttribute(material);
  }

  BaseMark::bindIDPropUniformAttributes(material);
  BaseMark::setProjectionUniformAttributes(material);

  material.setUniformAttribute("uViewProjMatrix",
                               ctx_.getViewProjMatrix().getDataArrayRef());
  if (hasProjection()) {
    material.setViewportAttributes(0, 0, ctx_.getWidth(), ctx_.getHeight());
  }

#if DO_DEVICE_LOST_TEST
  static bool do_device_lost_loop = true;
  if (do_device_lost_loop) {
    do_device_lost_loop = false;
    material.setUniformAttribute("uTestLoopEnd", 0);
  } else {
    material.setUniformAttribute("uTestLoopEnd", 1);
  }
#endif
}

void PointMark::updateRenderPropertyGpuResources(const std::vector<GpuId>& add_gpus,
                                                 const std::vector<GpuId>& remove_gpus) {
  for (auto const& prop : used_props_) {
    prop->initGpuResources(add_gpus, remove_gpus);
  }
}

bool PointMark::draw(const gfx::DeviceContext& device_ctx,
                     const PerGpuData& mark_gpu_data,
                     gfx::Framebuffer& framebuffer,
                     const int accumulator_index) {
  RENDER_LOG_SCOPE_P(device_ctx.getGpuId());
  // NOTE: shader should have been updated before calling this
  CHECK(!mark_gpu_data.fill_materials.empty() &&
        !mark_gpu_data.fill_primitive_assemblies.empty());

  auto const& root_gpu_data = mark_gpu_data.getRootPerGpuData();
  auto& primitive_assembly = mark_gpu_data.fill_primitive_assemblies[0];
  mark_gpu_data.fill_materials[0]->updateDescriptorSets();

  auto& render_pass = selectDrawRenderPass(root_gpu_data, accumulator_index);

  root_gpu_data.getCommandList()
      .pushLabel("Point draw")
      .beginRenderPass(render_pass, framebuffer)
      .drawVertices(*mark_gpu_data.pipelines[0],
                    *primitive_assembly->getVertexBuffer(),
                    primitive_assembly->numVertices(),
                    primitive_assembly->getVertexBufferOffsetBytes())
      .endRenderPass()
      .popLabel()
      .flush("PointMark draw", gfx::CommandList::SubmitType::kImmediateReturn);

  return true;
}

PointMark::operator std::string() const {
  return "PointMark " + std::string(ctx_.getRenderSessionKey());
}

}  // namespace QueryRenderer
