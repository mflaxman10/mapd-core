#include "PointMark.h"
#include "../Data/QueryDataTable.h"
#include "../Projections/Projection.h"
#include "../Scales/BaseScaleRef.h"
#include "../Utils/ShaderUtils.h"
#include "MarkProjectionShaderPolicy.h"
#include "Utils.h"

#include <GfxDriver/Drivers/GL/GLProfiler.h>
#include <GfxDriver/Drivers/GL/GLResourceManager.h>
#include <GfxDriver/Drivers/GL/OpenGLContext.h>

#include <GfxDriver/ShaderCompiler/ShaderManager.h>

#include <boost/algorithm/string/regex.hpp>
#include <boost/algorithm/string/replace.hpp>

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::ShaderStage;
using ::GfxDriver::GL::GLShader;
using ::GfxDriver::GL::VboLayoutAttrToShaderAttrMap;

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

  auto builders = vector_from_initializer_list<ShaderBuilderUqPtr>(
      {shader_mgr.createBuilder("Marks/pointTemplate.vert", ShaderStage::kVertex),
       shader_mgr.createBuilder("Marks/pointTemplate.frag", ShaderStage::kFragment)});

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

#ifndef HAVE_SPIRV
  std::array<std::string, 2> shaders = {shader_mgr.buildGlsl(*builders[0]),
                                        shader_mgr.buildGlsl(*builders[1])};
  ::GfxDriver::SubroutineMap merged_map = shader_mgr.mergeSubroutineMaps(builders);
#else
  std::array<GfxDriver::spirv_t, 2> spirv = {shader_mgr.buildSpirv(*builders[0]),
                                             shader_mgr.buildSpirv(*builders[1])};
#endif

  ::GfxDriver::DeviceContext::ContextGuard ctx_guard(nullptr, true);
  for (auto& itr : _perGpuData) {
    auto& qrmGpuData = itr.second.getRootPerGpuData();
    ctx_guard.activate(&qrmGpuData.getDeviceContext());
#ifndef HAVE_SPIRV
    itr.second.shaderPtr =
        qrmGpuData.getResourceManager().createShader(shaders[0], shaders[1]);
    itr.second.shaderPtr->setSubroutines(merged_map);
#else
    itr.second.shaderPtr = qrmGpuData.getResourceManager().createShader(
        spirv[0], spirv[1], GfxDriver::spirv_t());
#endif
  }

  _shaderDirty = false;

  // set the props dirty to force a rebind with the new shader
  setPropsDirty();
}

void PointMark::_buildFillVAO(PerGpuData& gpuData) {
  int cnt = 0;
  int vboSize = 0;
  int itrSize = 0;

  VboLayoutAttrToShaderAttrMap attrMap;
  for (auto& itr : _propBufLocState.vboProps) {
    if (!gpuData.shaderPtr->hasVertexAttribute(itr->getName())) {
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

  gpuData.vaoPtr = gpuData.getResourceManager().createVertexArray(attrMap);
}

void PointMark::_bindUniformProperties(GLShader* activeShader) {
  BaseMark::_bindKeyPropUniformAttributes(activeShader);

  for (auto prop : _propBufLocState.vboProps) {
    const auto& scaleRefPtr = prop->getScaleReference();
    if (scaleRefPtr != nullptr) {
      scaleRefPtr->bindUniforms(*activeShader, "_" + prop->getName());
    }
  }

  for (auto prop : _propBufLocState.uniformProps) {
    const auto& scaleRefPtr = prop->getScaleReference();
    if (scaleRefPtr != nullptr) {
      scaleRefPtr->bindUniforms(*activeShader, "_" + prop->getName());
    }

    if (activeShader->hasUniformAttribute(prop->getName())) {
      prop->bindUniformToRenderer(activeShader, prop->getName());
    }
  }

  for (auto prop : _propBufLocState.decimalProps) {
    prop->bindUniformScaleToRenderer(activeShader);
  }

  BaseMark::_bindIDPropUniformAttributes(activeShader);
  BaseMark::_bindUniformProperties(activeShader);

  activeShader->setUniformAttribute("uViewProjMatrix",
                                    _ctx.getViewProjMatrix().getDataArrayRef());
}

void PointMark::_updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                                  const std::set<GpuId>& usedGpus,
                                                  const std::set<GpuId>& unusedGpus) {
  for (auto prop : _usedProps) {
    prop->initGpuResources(ctx, usedGpus, unusedGpus);
  }
}

bool PointMark::draw(::GfxDriver::GL::OpenGLContext* glContext, const GpuId& gpuId) {
  // NOTE: shader should have been updated before calling this
  auto itr = _perGpuData.find(gpuId);
  if (itr == _perGpuData.end() || _isEmpty) {
    return false;
  }

  auto& qrmGpuData = itr->second.getRootPerGpuData();

  const ::GfxDriver::DeviceContext* dvc = &qrmGpuData.getDeviceContext();
  CHECK(itr->second.shaderPtr && dvc == glContext && itr->second.vaoPtr);

  // now bind the shader
  glContext->bindShader(itr->second.shaderPtr);
  glContext->bindVertexArray(itr->second.vaoPtr);

  if (hasProjection()) {
    ShaderUtils::bindViewportToShader(
        glContext, itr->second.shaderPtr, ShaderUtils::ViewportBindMode::HeightWidth);
  }

  _bindUniformProperties(itr->second.shaderPtr.get());
#ifndef HAVE_SPIRV
  itr->second.shaderPtr->bindSubroutines();  // Non-Spirv only
#endif

  // TODO(croot): render state stack -- push/pop
  glContext->enable(GL_PROGRAM_POINT_SIZE);

  // TODO(croot): make a wrapper function for changing this point setting in the
  // glContext? Or automatically set this for every gl context?
  MAPD_CHECK_GL_ERROR(glPointParameteri(GL_POINT_SPRITE_COORD_ORIGIN, GL_LOWER_LEFT));

  // now draw points
  // auto dataPtr = std::dynamic_pointer_cast<BaseQueryDataTableSQLJSON>(_dataPtr);
  glContext->drawVertexBuffers(GL_POINTS, 0, itr->second.vaoPtr->numVertices());

  // unset state
  glContext->disable(GL_PROGRAM_POINT_SIZE);

  return true;
}

PointMark::operator std::string() const {
  return "PointMark " + std::string(_ctx.getRenderSession());
}

}  // namespace QueryRenderer
