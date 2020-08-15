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

namespace QueryRenderer {

using ::GfxDriver::ShaderStage;
using ::GfxDriver::VboLayoutAttrToShaderAttrMap;
using ShaderBuilder = ::GfxDriver::ShaderManager::Builder;

PointMark::PointMark(const JSONLocation& obj_loc, QueryRendererContext& ctx)
    : BaseMark(GeomType::POINTS, ctx, obj_loc, QueryDataTableBaseType::BASIC_VBO, false)
    , _size(this, "size", ctx)
    , _fillColor(this, "fillColor", ctx)
    , _fillOpacity(this, "fillOpacity", ctx, true, false) {
  _usedProps = {&_x, &_y, &_size, &_opacity, &_fillColor, &_fillOpacity};

  _usedPropsConst.insert(_usedProps.begin(), _usedProps.end());
  _initPropertiesFromJSONObj(obj_loc, true, true);
  _initTransformsFromJSONObj(obj_loc, getCoordProps());
  _initGpuResources(_ctx, true);
  _jsonPath = obj_loc.getPathRef();
  _updateShader();
}

PointMark::~PointMark() {}

BaseRenderPropertyConstSet PointMark::_getUsedProps() const {
  return _usedPropsConst;
}

void PointMark::_initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                           const bool dataChanged,
                                           const bool init) {
  const auto prop_loc = obj_loc.getMember(JSONSchema_v1::Marks::kPropertiesProp);
  RUNTIME_EX_ASSERT(prop_loc.isValid() && prop_loc.isObject(),
                    RapidJSONUtils::createJsonParseError(
                        prop_loc.isValid() ? prop_loc : obj_loc,
                        "Mark objects must have a \"" +
                            std::string(JSONSchema_v1::Marks::kPropertiesProp) +
                            "\" property and it must be a JSON object."));

  auto prevPath = _propertiesJsonPath;
  _propertiesJsonPath = prop_loc.getPathRef();
  if (!_ctx.isJSONCacheUpToDate(prevPath, prop_loc) || dataChanged || init) {
    const auto objNumCheck = BaseMark::validateNumPropFunc(*this);
    const auto objColorCheck = BaseMark::validateColorPropFunc(*this);
    const auto initPropFunc = [this, dataChanged](const auto& prop_loc,
                                                  auto* prop,
                                                  auto validateTypeFunc,
                                                  auto postUpdateFunc,
                                                  auto postDataUpdateFunc,
                                                  auto postUpToDateFunc,
                                                  auto postEmptyFunc) {
      return BaseMark::initPropFromJSONObj(&_ctx,
                                           _dataPtr,
                                           dataChanged,
                                           prop_loc,
                                           prop,
                                           _propertiesJsonPath,
                                           validateTypeFunc,
                                           postUpdateFunc,
                                           postDataUpdateFunc,
                                           postUpToDateFunc,
                                           postEmptyFunc);
    };

    initPropFunc(
        prop_loc,
        &_x,
        objNumCheck,
        nullptr,
        nullptr,
        nullptr,
        [this, &prop_loc](const JSONLocation&) {
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              prop_loc,
              "\"" + _x.getName() + "\" mark property must exist for point marks."));
        });

    initPropFunc(
        prop_loc,
        &_y,
        objNumCheck,
        nullptr,
        nullptr,
        nullptr,
        [this, &prop_loc](const JSONLocation&) {
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              prop_loc,
              "\"" + _y.getName() + "\" mark property must exist for point marks."));
        });

    initPropFunc(
        prop_loc,
        &_size,
        objNumCheck,
        nullptr,
        nullptr,
        nullptr,
        [this, &prop_loc](const JSONLocation&) {
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              prop_loc,
              "\"" + _size.getName() + "\" mark property must exist for point marks."));
        });

    const auto prevFillColorType = _fillColor.getColorType();
    initPropFunc(prop_loc,
                 &_fillColor,
                 objColorCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this, &prop_loc](const JSONLocation&) {
                   THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
                       prop_loc,
                       "\"" + _fillColor.getName() +
                           "\" mark property must exist for point marks."));
                 });

    // TODO(scb): the vertex shader ends up multiplying the opacities together and storing
    // them in fColor.a which is necessary to allow scales to be bound. Shader code could
    // be simplified in cases where opacities are uniform, since we could just premultiply
    // all the values and feed the final opacity in fillColor.a. I'm not sure if this
    // optimization is worth worrying about.
    initPropFunc(prop_loc,
                 &_opacity,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const JSONLocation&) { _opacity.initializeValue(1.0f); });

    initPropFunc(prop_loc,
                 &_fillOpacity,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const JSONLocation&) { _fillOpacity.initializeValue(1.0f); });

    // validate the opacities with accumulation rendering
    // opacity/fillOpacity must be a uniform set to 1.0 if accumulation
    // is activated on the fillColor
    // TODO(croot): use opacity as a weight when accumulating
    const auto& fillColorScale = _fillColor.getScaleReference();
    RUNTIME_EX_ASSERT(
        !fillColorScale ||
            fillColorScale->getAccumulatorType() == AccumulatorType::kUndefined ||
            (!_opacity.isDataDriven() && _opacity.getUniformValue() >= 1.0f &&
             !_fillOpacity.isDataDriven() && _fillOpacity.getUniformValue() >= 1.0f),
        RapidJSONUtils::createJsonParseError(
            prop_loc,
            "Color property \"" + _fillColor.getName() +
                "\" is referencing an accumulator scale. The \"" + _opacity.getName() +
                "\" and \"" + _fillOpacity.getName() +
                "\" properties need to be explicitly set to 1 (without a scale "
                "reference) or removed "
                "from the vega. Opacities < 1 are currently unsupported with "
                "accumulation rendering."));

    _initIds(dataChanged);

    if (_fillColor.getColorType() != prevFillColorType) {
      setShaderDirty();
    }

    if (init || dataChanged) {
      _updateProps(_getUsedProps());
    }
  }
}

void PointMark::_updateShader() {
  RENDER_LOG_SCOPE();
  if (!_shaderDirty || !_perGpuData.size() || _isEmpty || !_ctx.isReadyForRender(*this)) {
    // early out
    RENDER_LOG() << "nothing to do";
    return;
  }
  RENDER_LOG() << "building shaders";

  auto& shader_mgr = _ctx.getShaderManager();

  auto builders = shader_mgr.createBuilderVector(
      {{"Marks/pointTemplate.vert"}, {"Marks/pointTemplate.frag"}});

  BaseMark::_setKeyInShaderBuilder(*builders[0]);

  for (auto prop : _propBufLocState.vboProps) {
    const auto& scaleRefPtr = prop->getScaleReference();
    if (scaleRefPtr != nullptr) {
      for (auto& builder : builders) {
        scaleRefPtr->buildSubroutineBindings(*builder, "_" + prop->getName());
      }
    }
  }

  for (auto prop : _propBufLocState.uniformProps) {
    const auto& scaleRefPtr = prop->getScaleReference();
    if (scaleRefPtr != nullptr) {
      for (auto& builder : builders) {
        scaleRefPtr->buildSubroutineBindings(*builder, "_" + prop->getName());
      }
    }
  }

  // Inject scale code as needed and handle projections
  BaseMark::_insertPropertyCodeInShaderBuilders(
      builders, _usedPropsConst, MarkProjectionShaderPolicy({&_x, &_y}));

  BaseMark::_setColorConvertSubroutines(*builders[0], _fillColor);

  _ctx.clearMarkShaders(*this);
  _ctx.buildMarkShaders(
      *this, MarkGpuResourceSlot::kFill, "PointMark Fill", std::move(builders));
  _shaderDirty = false;

  // set the props and pipeline dirty to force a rebind with the new shader
  setPropsDirty();
  setPipelinesDirty();
}

void PointMark::_buildPipelineDescriptors() {
  if (!_pipelineDescriptor) {
    _pipelineDescriptor = std::make_unique<gfx::PipelineDescriptor>();
    CHECK(_pipelineDescriptor);
  }

  _pipelineDescriptor->setEnableProgramPointSize(true);
  _pipelineDescriptor->setEnableMultisample(!hasAccumulator());
}

void PointMark::_buildPipelines(PerGpuData& perGpuData) {
  CHECK(perGpuData.fillPrimitiveAssemblies.size());
  CHECK(perGpuData.fillPrimitiveAssemblies[0]);
  CHECK(perGpuData.fillMaterials.size());
  CHECK(perGpuData.fillMaterials[0]);

  perGpuData.destroyPipelines();
  perGpuData.pipelines.push_back(perGpuData.getResourceManager().createPipeline(
      "PointMark Fill",
      _pipelineDescriptor.get(),
      perGpuData.fillMaterials[0].get(),
      perGpuData.fillPrimitiveAssemblies[0].get()));
  CHECK(perGpuData.pipelines[0]);
}

void PointMark::_buildFillPrimitiveAssemblies(PerGpuData& gpuData) {
  CHECK(!gpuData.fillMaterials.empty());

  int cnt = 0;
  int vboSize = 0;
  int itrSize = 0;

  VboLayoutAttrToShaderAttrMap attrMap;
  for (auto& itr : _propBufLocState.vboProps) {
    if (!gpuData.fillMaterials[0]->hasVertexAttribute(itr->getName())) {
      continue;
    }

    cnt++;
    auto gpuId = gpuData.getGpuId();
    itrSize = itr->size(gpuId);
    if (cnt == 1) {
      vboSize = itrSize;
    } else {
      RUNTIME_EX_ASSERT(itrSize == vboSize,
                        std::string(*this) +
                            ": Invalid point mark. The sizes of the vertex buffer "
                            "attributes do not match for gpuId " +
                            std::to_string(gpuId) + ". " + std::to_string(vboSize) +
                            "!=" + std::to_string(itrSize));
    }

    itr->addToVboAttrMap(gpuId, attrMap);
  }
  gpuData.fillPrimitiveAssemblies.clear();
  gpuData.fillPrimitiveAssemblies.push_back(
      gpuData.getResourceManager().createPrimitiveAssembly(
          "PointMark",
          gfx::PrimitiveTopology::kPointList,
          *gpuData.fillMaterials[0],
          attrMap));
}

void PointMark::_setUniformAttributes(PerGpuData& gpuData) {
  RENDER_LOG_SCOPE();
  auto& material = *gpuData.fillMaterials[0];
  material.clearResourceBindingCache();

  BaseMark::_bindKeyPropUniformAttributes(material);

  for (auto prop : _propBufLocState.vboProps) {
    const auto& scaleRefPtr = prop->getScaleReference();
    if (scaleRefPtr != nullptr) {
      scaleRefPtr->bindUniforms(material, "_" + prop->getName());
    }
  }

  for (auto prop : _propBufLocState.uniformProps) {
    const auto& scaleRefPtr = prop->getScaleReference();
    if (scaleRefPtr != nullptr) {
      scaleRefPtr->bindUniforms(material, "_" + prop->getName());
    }

    prop->setUniformAttribute(material, prop->getName());
  }

  for (auto prop : _propBufLocState.decimalProps) {
    prop->setDecimalScaleUniformAttribute(material);
  }

  BaseMark::_bindIDPropUniformAttributes(material);
  BaseMark::_setProjectionUniformAttributes(material);

  material.setUniformAttribute("uViewProjMatrix",
                               _ctx.getViewProjMatrix().getDataArrayRef());
  if (hasProjection()) {
    material.setViewportAttributes(0, 0, _ctx.getWidth(), _ctx.getHeight());
  }
}

void PointMark::_updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                                  const std::set<GpuId>& usedGpus,
                                                  const std::set<GpuId>& unusedGpus) {
  for (auto prop : _usedProps) {
    prop->initGpuResources(ctx, usedGpus, unusedGpus);
  }
}

bool PointMark::draw(const GfxDriver::DeviceContext& deviceContext,
                     const PerGpuData& markGpuData,
                     GfxDriver::Framebuffer& framebuffer) {
  RENDER_LOG_SCOPE_P(deviceContext.getGpuId());
  // NOTE: shader should have been updated before calling this
  CHECK(!markGpuData.fillMaterials.empty() &&
        !markGpuData.fillPrimitiveAssemblies.empty());

  auto const& root_gpu_data = markGpuData.getRootPerGpuData();
  auto& primitive_assembly = markGpuData.fillPrimitiveAssemblies[0];
  // TODO: color only if accumulation?
  root_gpu_data.getCommandList()
      .beginRenderPass(
          root_gpu_data.getCommonRenderPass(CommonRenderPassType::kAllAttachments),
          framebuffer,
          false)
      .drawVertices(*markGpuData.pipelines[0],
                    *primitive_assembly->getVertexBuffer(),
                    primitive_assembly->numVertices())
      .endRenderPass()
      .flush();

  return true;
}

PointMark::operator std::string() const {
  return "PointMark " + std::string(_ctx.getRenderSession());
}

}  // namespace QueryRenderer
