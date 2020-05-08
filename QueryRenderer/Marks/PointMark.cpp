#include "QueryRenderer/Marks/PointMark.h"

#include <glbinding/gl/functions.h>
#include <boost/algorithm/string/regex.hpp>
#include <boost/algorithm/string/replace.hpp>

#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/GLProfiler.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Data/QueryDataTable.h"
#include "QueryRenderer/Marks/MarkProjectionShaderPolicy.h"
#include "QueryRenderer/Marks/Utils.h"
#include "QueryRenderer/Projections/Projection.h"
#include "QueryRenderer/Scales/BaseScaleRef.h"
#include "Shared/scope.h"

using namespace gl;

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
    const auto initPropFunc = std::bind(BaseMark::initPropFromJSONObj,
                                        &_ctx,
                                        _dataPtr,
                                        dataChanged,
                                        std::placeholders::_1,
                                        std::placeholders::_2,
                                        _propertiesJsonPath,
                                        std::placeholders::_3,
                                        std::placeholders::_4,
                                        std::placeholders::_5,
                                        std::placeholders::_6,
                                        std::placeholders::_7);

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
  if (!_shaderDirty || !_perGpuData.size() || _isEmpty || !_ctx.isReadyForRender(*this)) {
    // early out
    return;
  }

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
  _ctx.buildMarkShaders(*this, MarkGpuResourceSlot::kFill, "PointMark Fill", builders);
  _shaderDirty = false;

  // set the props dirty to force a rebind with the new shader
  setPropsDirty();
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
          "PointMark", *gpuData.fillMaterials[0], attrMap));
}

void PointMark::_bindUniformProperties(GfxDriver::Material& activeMaterial) {
  BaseMark::_bindKeyPropUniformAttributes(activeMaterial);

  for (auto prop : _propBufLocState.vboProps) {
    const auto& scaleRefPtr = prop->getScaleReference();
    if (scaleRefPtr != nullptr) {
      scaleRefPtr->bindUniforms(activeMaterial, "_" + prop->getName());
    }
  }

  for (auto prop : _propBufLocState.uniformProps) {
    const auto& scaleRefPtr = prop->getScaleReference();
    if (scaleRefPtr != nullptr) {
      scaleRefPtr->bindUniforms(activeMaterial, "_" + prop->getName());
    }

    prop->bindUniformToRenderer(activeMaterial, prop->getName());
  }

  for (auto prop : _propBufLocState.decimalProps) {
    prop->bindUniformScaleToRenderer(activeMaterial);
  }

  BaseMark::_bindIDPropUniformAttributes(activeMaterial);
  BaseMark::_bindUniformProperties(activeMaterial);

  activeMaterial.setUniformAttribute("uViewProjMatrix",
                                     _ctx.getViewProjMatrix().getDataArrayRef());
}

void PointMark::_updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                                  const std::set<GpuId>& usedGpus,
                                                  const std::set<GpuId>& unusedGpus) {
  for (auto prop : _usedProps) {
    prop->initGpuResources(ctx, usedGpus, unusedGpus);
  }
}

bool PointMark::draw(const GfxDriver::DeviceContext& deviceContext,
                     const PerGpuData& markGpuData) {
  // NOTE: shader should have been updated before calling this
  CHECK(!markGpuData.fillMaterials.empty() &&
        !markGpuData.fillPrimitiveAssemblies.empty());
  auto gl_context = GfxDriver::GL::OpenGLContext::getGLFromDevice(deviceContext);

  ///////////////////////////////////////////////////////////////////////////////
  //
  // PIPELINE INIT

  auto pipeline_descriptor = gl_context->getResourceManager().createPipelineDescriptor();

  // mark-type-agnostic fixed pipeline state normally set by QueryRenderer::renderPasses()

  // make these the PD defaults?
  pipeline_descriptor->setEnableBlend(true);
  pipeline_descriptor->setBlendEquation(gfx::BlendEquation::kAdd);
  pipeline_descriptor->setBlendFunc(gfx::BlendFunc::kOne,
                                    gfx::BlendFunc::kOneMinusSrcAlpha);
  pipeline_descriptor->setEnableDepthTest(false);

  // dynamic pipeline actions/state normally set by QueryRenderer::renderPasses()

  pipeline_descriptor->setEnableMultisample(!hasAccumulator());

  // mark-type-specific actions/state

  pipeline_descriptor->setEnableProgramPointSize(true);

  // make this a PD default?
  pipeline_descriptor->setPointSpriteCoordOrigin(gfx::PointSpriteCoordOrigin::kLowerLeft);

  // END OF PIPELINE INIT
  //
  ///////////////////////////////////////////////////////////////////////////////

  ScopeGuard const unbind = [&] {
    pipeline_descriptor->setToDefault();
    gl_context->activatePipelineDescriptor(*pipeline_descriptor);
  };

  if (hasProjection()) {
    markGpuData.fillMaterials[0]->setViewportAttributes(
        0, 0, _ctx.getWidth(), _ctx.getHeight());
  }

  _bindUniformProperties(*markGpuData.fillMaterials[0]);

  pipeline_descriptor->setPrimitiveAssembly(markGpuData.fillPrimitiveAssemblies[0].get());
  pipeline_descriptor->setMaterial(markGpuData.fillMaterials[0].get());

  gl_context->activatePipelineDescriptor(*pipeline_descriptor);

  // now draw points
  gl_context->drawVertexBuffers(
      GL_POINTS, 0, markGpuData.fillPrimitiveAssemblies[0]->numVertices());

  return true;
}

PointMark::operator std::string() const {
  return "PointMark " + std::string(_ctx.getRenderSession());
}

}  // namespace QueryRenderer
