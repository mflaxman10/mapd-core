#include "QueryRenderer/Marks/PointMark.h"

#include <boost/algorithm/string/regex.hpp>
#include <boost/algorithm/string/replace.hpp>

#include "GfxDriver/Commands/CommandList.h"
#include "GfxDriver/Pipeline/Pipeline.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/ShaderCompiler/GlslStructBuilder.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Data/QueryDataTable.h"
#include "QueryRenderer/Marks/MarkProjectionShaderPolicy.h"
#include "QueryRenderer/Marks/RenderPropertyContainer.h"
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
    , size_{"size", ctx, *prop_mark_facade_} {
  using type = RenderPropertyCreateInfo::Type;
  using flag = RenderPropertyFlagBits;
  std::vector<RenderPropertyCreateInfo> render_property_ci{
      {type::kFillColor, flag::kUnspecified},
      {type::kFillOpacity, flag::kUnspecified, false, {1.0f}}};

  render_props_ = std::make_unique<RenderPropertyContainer>(
      ctx, *prop_mark_facade_, std::move(render_property_ci));

  used_props_ = {render_props_->x.get(),
                 render_props_->y.get(),
                 &size_,
                 render_props_->opacity.get(),
                 render_props_->fill_color.get(),
                 render_props_->fill_opacity.get()};

  used_props_const_.insert(used_props_.begin(), used_props_.end());
  initPropertiesFromJSONObj(obj_loc, true, true);
  initTransformsFromJSONObj(obj_loc, getCoordProps());
  json_path_ = obj_loc.getPathRef();
}

PointMark::~PointMark() {}

BaseRenderPropertyConstSet PointMark::getUsedProps() const {
  return used_props_const_;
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
    RUNTIME_EX_ASSERT(prop_loc.isObject(),
                      RapidJSONUtils::createJsonParseError(
                          prop_loc, "Property must be a json object."));

    render_props_->initFromJSONObj(obj_loc, data_changed);

    initPropFromJSONObj(
        &ctx_,
        data_,
        data_changed,
        prop_loc,
        &size_,
        properties_json_path_,
        BaseMark::validateNumPropFunc(*this),
        nullptr,
        nullptr,
        nullptr,
        [this, &prop_loc](const JSONLocation&) {
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              prop_loc,
              "\"" + size_.getName() + "\" mark property must exist for point marks."))
        });

    initIds(data_changed);

    if (init || data_changed) {
      updateProps(getUsedProps());
    }

    updateVisibility(render_props_->isFillActive());
  }
}

void PointMark::updateShader() {
  RENDER_LOG_SCOPE() << "building glsl shaders";

  auto& shader_mgr = ctx_.getShaderManager();

  // Create builders and replace tags
  auto builders = shader_mgr.createBuilderVector(
      {{"Marks/pointTemplate.vert"}, {"Marks/pointTemplate.frag"}});

  std::stringstream get_prop_ss;
  streamPropertyGetters(prop_buf_loc_state_.vbo_props, get_prop_ss);
  streamPropertyGetters(prop_buf_loc_state_.uniform_props, get_prop_ss);

  // Build vertex shader uniform render props
  gfx::GlslStructBuilder ubo_struct_builder("POINT_VERT_UBO_TYPE");
  ubo_struct_builder.addMember("uViewProjMatrix", gfx::BufferAttrType::kMat3x2f);
  ubo_struct_builder.addMember("invalidKey", gfx::BufferAttrType::kUint64);
  ubo_struct_builder.addMember("propCompressionBits", gfx::BufferAttrType::kUint);

  addCommonRenderPropUniforms(ubo_struct_builder);

  // Build vertex->fragment interface block
  gfx::GlslStructBuilder block_builder("FragmentShaderInputs");
  std::vector<gfx::GlslStructBuilder::Qualifier> quals = {
      gfx::GlslStructBuilder::Qualifier::kFlat};
  block_builder.addMember("fRowId", gfx::BufferAttrType::kUint64, quals);
  block_builder.addMember("fColor", gfx::BufferAttrType::kVec4f, quals);
  block_builder.addMember("fPointSize", gfx::BufferAttrType::kFloat, quals);
  if (hasAccumulator()) {
    block_builder.addMember("accumIdx", gfx::BufferAttrType::kInt, quals);
  }

  auto block_str = block_builder.createInterfaceBlockString(true);

  // vertex -> fragment interface block
  builders[0]->replaceFirstTag("FragmentShaderInputs", block_str);
  builders[1]->replaceFirstTag("FragmentShaderInputs", block_str);

  builders[0]->setExternalUniformBuffers({"SLAB_ADDRESS_TABLE_UBO"});

  BaseMark::setKeyInShaderBuilder(*builders[0]);

  // Vertex shader inputs
  builders[0]->replaceFirstTag("VertexProperties", buildVertexShaderInputs());
  builders[0]->replaceFirstTag("UniformProperties",
                               ubo_struct_builder.createStructString());
  builders[0]->replaceFirstTag("PropertyGetters", get_prop_ss.str());

  // Set multisampling flag
  // controls use of gl_SamplePosition
  builders[0]->replaceFirstTag("isMultiSampling",
                               std::to_string(needsMultisampleEnabled()));
  builders[1]->replaceFirstTag("isMultiSampling",
                               std::to_string(needsMultisampleEnabled()));

  builders[1]->replaceFirstTag("doDeviceLostTestLoop",
                               std::to_string(DO_DEVICE_LOST_TEST));

  auto build_subroutine_bindings = [&](BaseRenderPropertyConstSet& props) {
    for (auto const* prop : props) {
      auto const& scale_ref = prop->getScaleReference();
      if (scale_ref != nullptr) {
        for (auto& builder : builders) {
          scale_ref->buildSubroutineBindings(*builder, "_" + prop->getName());
        }
      }
    }
  };

  build_subroutine_bindings(prop_buf_loc_state_.vbo_props);
  build_subroutine_bindings(prop_buf_loc_state_.uniform_props);

  // Inject scale code as needed and handle projections
  BaseMark::insertPropertyCodeInShaderBuilders(
      builders,
      used_props_const_,
      MarkProjectionShaderPolicy({render_props_->x.get(), render_props_->y.get()}));

  BaseMark::setColorConvertSubroutines(*builders[0], render_props_->fill_color.get());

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

  pipeline_descriptor_->setRasterSampleCount(getRasterizationSampleCount());
}

void PointMark::buildPipelines(PerGpuData& per_gpu_data) {
  CHECK(per_gpu_data.fill_primitive_assemblies.size());
  CHECK(per_gpu_data.fill_primitive_assemblies[0]);
  CHECK(per_gpu_data.fill_materials.size());
  CHECK(per_gpu_data.fill_materials[0]);

  per_gpu_data.destroyPipelines();
  per_gpu_data.graphics_pipelines.push_back(
      per_gpu_data.getResourceManager().createGraphicsPipeline(
          "PointMark Fill",
          *per_gpu_data.fill_materials[0],
          *pipeline_descriptor_,
          per_gpu_data.fill_primitive_assemblies[0].get()));
  CHECK(per_gpu_data.graphics_pipelines[0]);

  per_gpu_data.graphics_pipelines[0]->create(
      per_gpu_data.getRootPerGpuData().getCommonRenderPass(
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

  updateSlabAddressTableAndPropCompressionBitsUniforms(
      gpu_data,
      {render_props_->x->getDataColumnNameRef(),
       render_props_->y->getDataColumnNameRef()});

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
      .drawVertices(*mark_gpu_data.graphics_pipelines[0],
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
