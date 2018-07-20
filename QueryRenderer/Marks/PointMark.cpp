#include "PointMark.h"
#include "../Data/QueryDataTable.h"
#include "../Projections/Projection.h"
#include "../Scales/ScaleRef.h"
#include "../Utils/ShaderUtils.h"

#include <Rendering/Renderer/GL/GLProfiler.h>
#include <Rendering/Renderer/GL/GLResourceManager.h>
#include <Rendering/ShaderCompiler/Library.h>

#include <boost/algorithm/string/regex.hpp>
#include <boost/algorithm/string/replace.hpp>

using namespace gl;

namespace QueryRenderer {

using rapidjson::Value;
using ::Rendering::GL::GLRenderer;
using ::Rendering::GL::GLResourceManagerShPtr;
using ::Rendering::GL::Resources::GLShader;
using ::Rendering::GL::Resources::VboLayoutAttrToShaderAttrMap;

struct PointMarkProjectionPolicy {
  static void UpdateShader(std::string& markShaderSrc,
                           const ProjectionShaderShPtr& xProjectionShaderSrcPtr,
                           const ProjectionShaderShPtr& yProjectionShaderSrcPtr) {
    auto declFuncRange = ShaderUtils::getGLSLFunctionBounds(
        markShaderSrc, std::string(PointMarkProjectionPolicy::DeclFuncNameStr));
    auto yDeclStr = xProjectionShaderSrcPtr->getDecl();
    markShaderSrc.insert(declFuncRange.begin(), yDeclStr.begin(), yDeclStr.end());

    auto xDeclStr = yProjectionShaderSrcPtr->getDecl();
    markShaderSrc.insert(declFuncRange.begin(), xDeclStr.begin(), xDeclStr.end());

    Projection::updateShaderFunction(
        markShaderSrc, "projectx", "inTx", xProjectionShaderSrcPtr);
    Projection::updateShaderFunction(
        markShaderSrc, "projecty", "inTy", yProjectionShaderSrcPtr);
  }

  static constexpr char DeclFuncNameStr[] = "projectx";
};
constexpr char PointMarkProjectionPolicy::DeclFuncNameStr[];

PointMark::PointMark(const Value& obj,
                     const rapidjson::Pointer& objPath,
                     const QueryRendererContextShPtr& ctx)
    : BaseMark(GeomType::POINTS,
               ctx,
               obj,
               objPath,
               QueryDataTableBaseType::BASIC_VBO,
               false)
    , _size(this, "size", ctx)
    , _fillColor(this, "fillColor", ctx)
    , _fillOpacity(this, "fillOpacity", ctx, true, false) {
  _usedProps = {&_x, &_y, &_size, &_opacity, &_fillColor, &_fillOpacity};

  // TODO(scb): BaseMark should handle id
  if (_ctx->doHitTest()) {
    _usedProps.insert(&_id);
  }
  _usedPropsConst.insert(_usedProps.begin(), _usedProps.end());
  _initPropertiesFromJSONObj(obj, objPath, true, true);
  _initGpuResources(_ctx.get(), true);
  _jsonPath = objPath;
  _updateShader();
}

PointMark::~PointMark() {}

BaseRenderPropertyConstSet PointMark::_getUsedProps() const {
  return _usedPropsConst;
}

void PointMark::_initPropertiesFromJSONObj(const Value& obj,
                                           const rapidjson::Pointer& objPath,
                                           const bool dataChanged,
                                           const bool init) {
  // TODO(croot): move "properties" to a const somewhere
  std::string propertiesProp = "properties";

  Value::ConstMemberIterator mitr;

  RUNTIME_EX_ASSERT((mitr = obj.FindMember(propertiesProp.c_str())) != obj.MemberEnd(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getUserWidgetIds(),
                        obj,
                        "mark objects must have a \"properties\" property."));

  const Value& propObj = mitr->value;

  auto prevPath = _propertiesJsonPath;
  _propertiesJsonPath = objPath.Append(propertiesProp.c_str(), propertiesProp.length());
  if (!_ctx->isJSONCacheUpToDate(prevPath, propObj) || dataChanged || init) {
    RUNTIME_EX_ASSERT(propObj.IsObject(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getUserWidgetIds(),
                          propObj,
                          "The \"properties\" property of marks must be a json object."));

    const auto objNumCheck = BaseMark::validateNumPropFunc(*this);
    const auto objColorCheck = BaseMark::validateColorPropFunc(*this);
    const auto initPropFunc = std::bind(BaseMark::initPropFromJSONObj,
                                        _ctx,
                                        _dataPtr,
                                        dataChanged,
                                        std::placeholders::_1,
                                        std::placeholders::_2,
                                        std::placeholders::_3,
                                        _propertiesJsonPath,
                                        std::placeholders::_4,
                                        std::placeholders::_5,
                                        std::placeholders::_6,
                                        std::placeholders::_7,
                                        std::placeholders::_8);

    initPropFunc(
        propObj,
        &_x,
        _xJsonPath,
        objNumCheck,
        nullptr,
        nullptr,
        nullptr,
        [this, &propObj](const Value&) {
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              _ctx->getUserWidgetIds(),
              propObj,
              "\"" + _x.getName() + "\" mark property must exist for point marks."));
        });

    initPropFunc(
        propObj,
        &_y,
        _yJsonPath,
        objNumCheck,
        nullptr,
        nullptr,
        nullptr,
        [this, &propObj](const Value&) {
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              _ctx->getUserWidgetIds(),
              propObj,
              "\"" + _y.getName() + "\" mark property must exist for point marks."));
        });

    initPropFunc(
        propObj,
        &_size,
        _sizeJsonPath,
        objNumCheck,
        nullptr,
        nullptr,
        nullptr,
        [this, &propObj](const Value&) {
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              _ctx->getUserWidgetIds(),
              propObj,
              "\"" + _size.getName() + "\" mark property must exist for point marks."));
        });

    initPropFunc(propObj,
                 &_fillColor,
                 _fillColorJsonPath,
                 objColorCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this, &propObj](const Value& jsonval) {
                   THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
                       _ctx->getUserWidgetIds(),
                       propObj,
                       "\"" + _fillColor.getName() +
                           "\" mark property must exist for point marks."));
                 });

    // TODO(scb): the vertex shader ends up multiplying the opacities together and storing
    // them in fColor.a which is necessary to allow scales to be bound. Shader code could
    // be simplified in cases where opacities are uniform, since we could just premultiply
    // all the values and feed the final opacity in fillColor.a. I'm not sure if this
    // optimization is worth worrying about.
    initPropFunc(propObj,
                 &_opacity,
                 _opacityJsonPath,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) { _opacity.initializeValue(1.0f); });

    initPropFunc(propObj,
                 &_fillOpacity,
                 _fillOpacityJsonPath,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) { _fillOpacity.initializeValue(1.0f); });

    // validate the opacities with accumulation rendering
    // opacity/fillOpacity must be a uniform set to 1.0 if accumulation
    // is activated on the fillColor
    // TODO(croot): use opacity as a weight when accumulating
    const auto& fillColorScale = _fillColor.getScaleReference();
    RUNTIME_EX_ASSERT(
        !fillColorScale ||
            fillColorScale->getAccumulatorType() == AccumulatorType::UNDEFINED ||
            (!_opacity.isDataDriven() && _opacity.getUniformValue() >= 1.0f &&
             !_fillOpacity.isDataDriven() && _fillOpacity.getUniformValue() >= 1.0f),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(),
            propObj,
            "Color property \"" + _fillColor.getName() +
                "\" is referencing an accumulator scale. The \"" + _opacity.getName() +
                "\" and \"" + _fillOpacity.getName() +
                "\" properties need to be explicitly set to 1 (without a scale "
                "reference) or removed "
                "from the vega. Opacities < 1 are currently unsupported with "
                "accumulation rendering."));

    BaseMark::initIdPropertyFromJSONObj(*this, _id, _idJsonPath, dataChanged, propObj);

    if (init || dataChanged) {
      _updateProps(_getUsedProps());
    }
  }
}

void PointMark::_updateShader() {
  // TODO(croot): need to determine a build-appropriate way to access
  // shaders. The best way probably is to create a cmake build
  // script that converts all shaders into their own header
  // files with static strings of the shader's source to access.

  if (!_shaderDirty || !_perGpuData.size() || _isEmpty || !_ctx->isReadyForRender()) {
    // early out
    return;
  }

  std::vector<std::string> shaderSrcs = {
      _ctx->getShaderLibrary()->get("Marks/pointTemplate.vert"),
      _ctx->getShaderLibrary()->get("Marks/pointTemplate.frag")};

  BaseMark::_setKeyInShaderSrc(shaderSrcs[0]);

  // update all the types first
  for (const auto& prop : _usedPropsConst) {
    ShaderUtils::setRenderPropertyTypeInShaderSrc(*prop, shaderSrcs[0]);
  }

  // now set props as uniform or vertex attrs
  for (auto& prop : _vboProps) {
    ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(*prop, shaderSrcs[0], false);
  }

  for (auto& prop : _uniformProps) {
    ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(*prop, shaderSrcs[0], true);
  }

  boost::replace_first(
      shaderSrcs[0],
      "<colorConvertSubroutines>",
      _ctx->getShaderLibrary()->get("Marks/colorConvertSubroutines.glsl"));

  bool idUniform = true;
  if (_ctx->doHitTest()) {
    idUniform = !_id.hasVboPtr();
  }
  ShaderUtils::setRenderPropertyTypeInShaderSrc(_id, shaderSrcs[0]);
  ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(_id, shaderSrcs[0], idUniform);
  ShaderUtils::setRenderPropertyTypeInShaderSrc(_id, shaderSrcs[1]);
  ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(_id, shaderSrcs[1], idUniform);

  // Inject scale code as needed and handle projections
  BaseMark::_insertFeatureCodeInShaderSrcs(shaderSrcs, _usedPropsConst);

  // Verify projection
  if (hasProjection()) {
    const auto projectionPtr = getProjection();
    RUNTIME_EX_ASSERT(
        projectionPtr,
        "Point mark references a projection but no projection object was found.");
    projectionPtr->updateShader(shaderSrcs[0], PointMarkProjectionPolicy());
  }

  BaseMark::_updateShader(shaderSrcs[0], shaderSrcs[1]);

  // TODO(croot): How would we share shaders across different
  // query renderers?

  // TODO(croot): Make thread safe?

  GLRenderer* prevRenderer = GLRenderer::getCurrentThreadRenderer();
  GLRenderer* currRenderer = nullptr;
  RootPerGpuDataShPtr qrmGpuData;
  for (auto& itr : _perGpuData) {
    qrmGpuData = itr.second.getRootPerGpuData();
    qrmGpuData->makeActiveOnCurrentThread();
    currRenderer = dynamic_cast<GLRenderer*>(qrmGpuData->rendererPtr.get());

    itr.second.shaderPtr = currRenderer->getResourceManager()->createShader(
        ShaderUtils::addShaderExtensionAndPreprocessorInfo(shaderSrcs[0]),
        ShaderUtils::addShaderExtensionAndPreprocessorInfo(shaderSrcs[1]));

    // TODO(croot): should I make make the current thread
    // have an inactive renderer?
  }

  if (currRenderer && prevRenderer != currRenderer) {
    if (prevRenderer) {
      prevRenderer->makeActiveOnCurrentThread();
    } else {
      currRenderer->makeInactive();
    }
  }

  _shaderDirty = false;

  // set the props dirty to force a rebind with the new shader
  setPropsDirty();
}

void PointMark::_buildFillVAO(const GpuId& gpuId,
                              ::Rendering::GL::GLRenderer* renderer,
                              ::Rendering::GL::GLResourceManagerShPtr& rsrcMgr,
                              PerGpuData& gpuData) {
  int cnt = 0;
  int vboSize = 0;
  int itrSize = 0;

  VboLayoutAttrToShaderAttrMap attrMap;
  for (auto& itr : _vboProps) {
    if (!gpuData.shaderPtr->hasVertexAttribute(itr->getName())) {
      continue;
    }

    cnt++;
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

  gpuData.vaoPtr = rsrcMgr->createVertexArray(attrMap);
}

void PointMark::_bindUniformProperties(GLShader* activeShader) {
  BaseMark::_bindKeyPropUniformAttributes(activeShader);

  GLShader::SubroutineMap subroutines;
  for (auto prop : _vboProps) {
    const ScaleRefShPtr& scalePtr = prop->getScaleReference();
    if (scalePtr != nullptr) {
      scalePtr->bindUniformsToRenderer(activeShader, subroutines, "_" + prop->getName());
    }
  }

  for (auto prop : _uniformProps) {
    const ScaleRefShPtr& scalePtr = prop->getScaleReference();
    if (scalePtr != nullptr) {
      scalePtr->bindUniformsToRenderer(activeShader, subroutines, "_" + prop->getName());
    }

    if (activeShader->hasUniformAttribute(prop->getName())) {
      prop->bindUniformToRenderer(activeShader, prop->getName());
    }
  }

  for (auto prop : _decimalProps) {
    prop->bindUniformScaleToRenderer(activeShader);
  }

  BaseMark::_bindIDPropUniformAttributes(activeShader);
  BaseMark::_bindUniformProperties(activeShader);
  BaseMark::_setColorConvertSubroutines(activeShader, _fillColor, subroutines);

  if (subroutines.size()) {
    activeShader->setSubroutines(subroutines);
  }

  activeShader->setUniformAttribute("uViewProjMatrix",
                                    _ctx->getViewProjMatrix().getDataArrayRef());
}

void PointMark::_updateRenderPropertyGpuResources(const QueryRendererContext* ctx,
                                                  const std::set<GpuId>& usedGpus,
                                                  const std::set<GpuId>& unusedGpus) {
  for (auto prop : _usedProps) {
    prop->initGpuResources(ctx, usedGpus, unusedGpus);
  }
}

bool PointMark::draw(GLRenderer* renderer, const GpuId& gpuId) {
  // NOTE: shader should have been updated before calling this
  auto itr = _perGpuData.find(gpuId);
  if (itr == _perGpuData.end() || _isEmpty) {
    return false;
  }

  RootPerGpuDataShPtr qrmGpuData = itr->second.getRootPerGpuData();
  CHECK(qrmGpuData);

  ::Rendering::Renderer* rndr = qrmGpuData->rendererPtr.get();
  CHECK(itr->second.shaderPtr && rndr == renderer && itr->second.vaoPtr);

  // now bind the shader
  renderer->bindShader(itr->second.shaderPtr);
  renderer->bindVertexArray(itr->second.vaoPtr);

  if (hasProjection()) {
    ShaderUtils::bindViewportToShader(
        renderer, itr->second.shaderPtr, ShaderUtils::ViewportBindMode::HeightWidth);
  }

  _bindUniformProperties(itr->second.shaderPtr.get());

  // TODO(croot): render state stack -- push/pop
  renderer->enable(GL_PROGRAM_POINT_SIZE);

  // TODO(croot): make a wrapper function for changing this point setting in the renderer?
  // Or automatically set this for every gl context?
  MAPD_CHECK_GL_ERROR(glPointParameteri(GL_POINT_SPRITE_COORD_ORIGIN, GL_LOWER_LEFT));

  // now draw points
  // auto dataPtr = std::dynamic_pointer_cast<BaseQueryDataTableSQLJSON>(_dataPtr);
  renderer->drawVertexBuffers(GL_POINTS, 0, itr->second.vaoPtr->numVertices());

  // unset state
  renderer->disable(GL_PROGRAM_POINT_SIZE);

  return true;
}

PointMark::operator std::string() const {
  return "PointMark " + to_string(_ctx->getUserWidgetIds());
}

}  // namespace QueryRenderer
