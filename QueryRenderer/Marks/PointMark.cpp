#include "PointMark.h"
#include "../Data/QueryDataTable.h"
#include "../Scales/ScaleRef.h"
#include "../Projections/Projection.h"
#include "shaders/pointTemplate_vert.h"
#include "shaders/pointTemplate_frag.h"
#include "../Utils/ShaderUtils.h"
#include "../Projections/Projection.h"

#include <Rendering/Renderer/GL/GLResourceManager.h>

#include <boost/algorithm/string/replace.hpp>
#include <boost/algorithm/string/regex.hpp>

using namespace gl;

namespace QueryRenderer {

using ::Rendering::GL::GLRenderer;
using ::Rendering::GL::GLResourceManagerShPtr;
using ::Rendering::GL::Resources::GLShader;
using ::Rendering::GL::Resources::VboLayoutAttrToShaderAttrMap;
using rapidjson::Value;

struct PointMarkProjectionPolicy {
  static void UpdateShader(std::string& markShaderSrc,
                           const ProjectionShaderShPtr& xProjectionShaderSrcPtr,
                           const ProjectionShaderShPtr& yProjectionShaderSrcPtr) {
    auto declFuncRange =
        ShaderUtils::getGLSLFunctionBounds(markShaderSrc, std::string(PointMarkProjectionPolicy::DeclFuncNameStr));
    auto yDeclStr = xProjectionShaderSrcPtr->getDecl();
    markShaderSrc.insert(declFuncRange.begin(), yDeclStr.begin(), yDeclStr.end());

    auto xDeclStr = yProjectionShaderSrcPtr->getDecl();
    markShaderSrc.insert(declFuncRange.begin(), xDeclStr.begin(), xDeclStr.end());

    Projection::updateShaderFunction(markShaderSrc, "projectx", "inTx", xProjectionShaderSrcPtr);
    Projection::updateShaderFunction(markShaderSrc, "projecty", "inTy", yProjectionShaderSrcPtr);
  }

  static constexpr char DeclFuncNameStr[] = "projectx";
};
constexpr char PointMarkProjectionPolicy::DeclFuncNameStr[];

PointMark::PointMark(const Value& obj, const rapidjson::Pointer& objPath, const QueryRendererContextShPtr& ctx)
    : BaseMark(GeomType::POINTS, ctx, obj, objPath, QueryDataTableBaseType::BASIC_VBO, false),
      x(this, "x", ctx),
      y(this, "y", ctx),
      z(this, "z", ctx),
      size(this, "size", ctx),
      opacity(this, "opacity", ctx),

      // TODO(croot): let's log a warning and continue onwards if
      // hit testing is asked for, but the input sql data doesn't
      // have an id.
      id(this, "id", ctx, false),
      fillColor(this, "fillColor", ctx),
      fillOpacity(this, "fillOpacity", ctx) {
  _initPropertiesFromJSONObj(obj, objPath, true, true);
  _initGpuResources(_ctx.get(), true);
  _jsonPath = objPath;
  _updateShader();
}

PointMark::~PointMark() {}

std::set<const BaseRenderProperty*> PointMark::_getUsedProps() const {
  std::set<const BaseRenderProperty*> rtn = {&x, &y, &size, &opacity, &fillColor, &fillOpacity};  // TODO(croot) add z
  if (_ctx->doHitTest()) {
    rtn.insert(&id);
  }
  return rtn;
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
                        _ctx->getUserWidgetIds(), obj, "mark objects must have a \"properties\" property."));

  const Value& propObj = mitr->value;

  auto prevPath = _propertiesJsonPath;
  _propertiesJsonPath = objPath.Append(propertiesProp.c_str(), propertiesProp.length());
  if (!_ctx->isJSONCacheUpToDate(prevPath, propObj) || dataChanged || init) {
    RUNTIME_EX_ASSERT(
        propObj.IsObject(),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(), propObj, "The \"properties\" property of marks must be a json object."));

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

    initPropFunc(propObj, &x, _xJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this, &propObj](const Value&) {
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getUserWidgetIds(), propObj, "\"" + x.getName() + "\" mark property must exist for point marks."));
    });

    initPropFunc(propObj, &y, _yJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this, &propObj](const Value&) {
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getUserWidgetIds(), propObj, "\"" + y.getName() + "\" mark property must exist for point marks."));
    });

    initPropFunc(propObj, &z, _zJsonPath, objNumCheck, nullptr, nullptr, nullptr, nullptr);

    initPropFunc(propObj, &size, _sizeJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this, &propObj](const Value&) {
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getUserWidgetIds(), propObj, "\"" + size.getName() + "\" mark property must exist for point marks."));
    });

    initPropFunc(propObj,
                 &fillColor,
                 _fillColorJsonPath,
                 objColorCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this, &propObj](const Value& jsonval) {
                   THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
                       _ctx->getUserWidgetIds(),
                       propObj,
                       "\"" + fillColor.getName() + "\" mark property must exist for point marks."));
                 });

    // TODO(scb): the vertex shader ends up multiplying the opacities together and storing them in fColor.a which
    // is necessary to allow scales to be bound. Shader code could be simplified in cases where opacities are
    // uniform, since we could just premultiply all the values and feed the final opacity in fillColor.a.
    // I'm not sure if this optimization is worth worrying about.
    initPropFunc(propObj, &opacity, _opacityJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this](const Value&) {
      opacity.initializeValue(1.0f);
    });

    initPropFunc(
        propObj, &fillOpacity, _fillOpacityJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this](const Value&) {
          fillOpacity.initializeValue(1.0f);
        });

    // validate the opacities with accumulation rendering
    // opacity/fillOpacity must be a uniform set to 1.0 if accumulation
    // is activated on the fillColor
    // TODO(croot): use opacity as a weight when accumulating
    const auto& fillColorScale = fillColor.getScaleReference();
    RUNTIME_EX_ASSERT(!fillColorScale || fillColorScale->getAccumulatorType() == AccumulatorType::UNDEFINED ||
                          (!opacity.isDataDriven() && opacity.getUniformValue() >= 1.0f &&
                           !fillOpacity.isDataDriven() && fillOpacity.getUniformValue() >= 1.0f),
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getUserWidgetIds(),
                          propObj,
                          "Color property \"" + fillColor.getName() + "\" is referencing an accumulator scale. The \"" +
                              opacity.getName() + "\" and \"" + fillOpacity.getName() +
                              "\" properties need to be explicitly set to 1 (without a scale reference) or removed "
                              "from the vega. Opacities < 1 are currently unsupported with accumulation rendering."));

    BaseMark::initIdPropertyFromJSONObj(*this, id, _idJsonPath, dataChanged, propObj);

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

  if (!_shaderDirty || !_perGpuData.size() || _isEmpty) {
    // early out
    return;
  }

  std::string vertSrc(PointTemplate_Vert::source);
  std::string fragSrc(PointTemplate_Frag::source);

  std::vector<BaseRenderProperty*> props = {&x, &y, &size, &opacity, &fillColor, &fillOpacity};

  BaseMark::_setKeyInShaderSrc(vertSrc);

  // update all the types first
  for (auto& prop : props) {
    ShaderUtils::setRenderPropertyTypeInShaderSrc(*prop, vertSrc);
  }

  // now set props as uniform or vertex attrs
  for (auto& prop : _vboProps) {
    ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(*prop, vertSrc, false);
  }

  for (auto& prop : _uniformProps) {
    ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(*prop, vertSrc, true);
  }

  bool idUniform = true;
  if (_ctx->doHitTest()) {
    props.push_back(&id);
    idUniform = !id.hasVboPtr();
  }
  ShaderUtils::setRenderPropertyTypeInShaderSrc(id, vertSrc);
  ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(id, vertSrc, idUniform);
  ShaderUtils::setRenderPropertyTypeInShaderSrc(id, fragSrc);
  ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(id, fragSrc, idUniform);

  // now insert any additional functionality
  // std::unordered_map<std::string, BaseScale*> visitedScales;
  std::unordered_map<std::string, BaseScale*>::iterator itr;

  std::string funcName, propName, propFuncName;
  ShaderUtils::str_itr_range funcRange;

  for (auto prop : props) {
    const ScaleRefShPtr& scalePtr = prop->getScaleReference();

    propName = prop->getName();
    propFuncName = prop->getGLSLFunc();

    addProjectionFuncToProp(propName, propFuncName);

    if (scalePtr != nullptr) {
      // NOTE: Because the domains of scales can be coerced into
      // the render property's type, we need to provide a new
      // set of GLSL code for each scale reference, even tho
      // it is possible to reference the same scale multiple times.

      // TODO(croot): there are ways we can reduce the amount of
      // shader code here. Domains of certain scales can be coerced,
      // but not all scales, so we can find some optimizations there.
      // Also, ranges can not be coerced, so optimizations can be
      // do there as well, but it is likely rare that the same
      // scale be referenced many times at this point (11/9/15), so
      // it's probably not worth the effort to optimize at this point.
      std::string suffix = "_" + prop->getName();
      funcRange = ShaderUtils::getGLSLFunctionBounds(vertSrc, propFuncName);

      RUNTIME_EX_ASSERT(!funcRange.empty(),
                        std::string(*this) + ": Cannot find a properly defined \"" + propFuncName +
                            "\" function in the vertex shader.");

      std::string scaleCode = scalePtr->getGLSLCode(suffix);

      boost::replace_range(vertSrc, funcRange, scaleCode);

      funcName = scalePtr->getScaleGLSLFuncName(suffix);

      if (prop->isDecimal()) {
        if (*prop->getOutTypeGL() == *scalePtr->getDomainTypeGL()) {
          boost::replace_all(vertSrc,
                             propFuncName + "(" + propName + ")",
                             funcName + "(convertDecimalToDouble(" + propName + ", " + propName + "_ExpScale))");

        } else {
          std::string domainType = scalePtr->getDomainGLSLTypeName(suffix);
          boost::replace_all(
              vertSrc,
              propFuncName + "(" + propName + ")",
              funcName + "(" + domainType + "(convertDecimalToDouble(" + propName + ", " + propName + "_ExpScale)))");
        }
      } else {
        if (*prop->getInTypeGL() == *scalePtr->getDomainTypeGL()) {
          boost::replace_all(vertSrc, propFuncName + "(" + propName + ")", funcName + "(" + propName + ")");

        } else {
          std::string domainType = scalePtr->getDomainGLSLTypeName(suffix);
          boost::replace_all(
              vertSrc, propFuncName + "(" + propName + ")", funcName + "(" + domainType + "(" + propName + "))");
        }
      }
    } else if (prop->isDecimal()) {
      boost::replace_all(vertSrc,
                         propFuncName + "(" + propName + ")",
                         "convertDecimalToDouble(" + propName + ", " + propName + "_ExpScale)");
    }
  }

  if (hasProjection()) {
    const auto projectionPtr = getProjection();
    RUNTIME_EX_ASSERT(projectionPtr, "Point mark references a projection but no projection object was found.");
    projectionPtr->updateShader(vertSrc, PointMarkProjectionPolicy());
  }

  BaseMark::_updateShader(vertSrc, fragSrc);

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

    GLResourceManagerShPtr rsrcMgr = currRenderer->getResourceManager();

    itr.second.shaderPtr = rsrcMgr->createShader(ShaderUtils::addShaderExtensionAndPreprocessorInfo(vertSrc),
                                                 ShaderUtils::addShaderExtensionAndPreprocessorInfo(fragSrc));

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
                            ": Invalid point mark. The sizes of the vertex buffer attributes do not match for gpuId " +
                            std::to_string(gpuId) + ". " + std::to_string(vboSize) + "!=" + std::to_string(itrSize));
    }

    itr->addToVboAttrMap(gpuId, attrMap);
  }

  gpuData.vaoPtr = rsrcMgr->createVertexArray(attrMap);
}

void PointMark::_buildStrokeVAO(const GpuId& gpuId,
                                ::Rendering::GL::GLRenderer* renderer,
                                ::Rendering::GL::GLResourceManagerShPtr& rsrcMgr,
                                PerGpuData& gpuData) {
  // noop
  // TODO(croot): support stroking of points
}

void PointMark::_bindUniformProperties(GLShader* activeShader) {
  std::unordered_map<std::string, std::string> subroutines;

  // TODO(croot): create a static invalidKeyAttrName string on the class
  static const std::string invalidKeyAttrName = "invalidKey";
  if (key.hasVboPtr()) {
    if (activeShader->hasUniformAttribute(invalidKeyAttrName)) {
      auto type = activeShader->getUniformAttributeGLType(invalidKeyAttrName);
      auto vboPtr = key.getVboPtr();
      CHECK(vboPtr);
      auto queryResultBuffer = dynamic_cast<QueryResultVertexBuffer*>(vboPtr.get());
      if (queryResultBuffer) {
        auto queryDataLayoutPtr = queryResultBuffer->getQueryDataLayout();
        CHECK(queryDataLayoutPtr);
        if (type == GL_INT) {
          activeShader->setUniformAttribute<int>(invalidKeyAttrName, static_cast<int>(queryDataLayoutPtr->invalidKey));
        } else if (type == GL_INT64_NV) {
          activeShader->setUniformAttribute<int64_t>(invalidKeyAttrName, queryDataLayoutPtr->invalidKey);
        } else {
          THROW_RUNTIME_EX("Unsupported invalid key gl type " + ::Rendering::GL::gl_type_to_string(type));
        }
      }
    }
  }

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

  // TODO(croot): fold this into the base class
  if (_ctx->doHitTest() && _dataPtr) {
    auto sqlDataPtr = std::dynamic_pointer_cast<BaseQueryDataTableSQL>(_dataPtr);
    auto jsonDataPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(_dataPtr);
    if (sqlDataPtr && jsonDataPtr) {
      auto tableId = sqlDataPtr->getPrimaryTableId();
      auto idx = _ctx->getDataIndex(jsonDataPtr->getNameRef());
      CHECK(idx >= 0 && idx < 31);
      activeShader->setUniformAttribute("uTableId", tableId);
      activeShader->setUniformAttribute("uDataId", idx);
      activeShader->setUniformAttribute("uNodeIdx", static_cast<int>(_ctx->getNodeIdx()));
    }
  }

  BaseMark::_bindUniformProperties(activeShader);

  auto fillColorType = fillColor.getColorType();
  // Note that some GLSL compilers do not optimize out all subroutines. Here we check to see if the unpackColor
  // subroutine still exists in the shader.
  auto unpackColor = fillColor.isColorPacked() || activeShader->hasSubroutine("unpackColor");
  switch (fillColorType) {
    case ::Rendering::Colors::ColorType::RGBA:
      subroutines["transformColorToRGB"] = "transformRGBtoRGB";
      if (unpackColor) {
        subroutines["unpackColor"] = "unpackRGBAColor";
      }
      break;
    case ::Rendering::Colors::ColorType::HSL:
      subroutines["transformColorToRGB"] = "transformHSLtoRGB";
      break;
    case ::Rendering::Colors::ColorType::LAB:
      subroutines["transformColorToRGB"] = "transformLABtoRGB";
      if (unpackColor) {
        subroutines["unpackColor"] = "unpackLABColor";
      }
      break;
    case ::Rendering::Colors::ColorType::HCL:
      subroutines["transformColorToRGB"] = "transformHCLtoRGB";
      break;
    default:
      THROW_RUNTIME_EX(std::string(*this) + ": unsupported fill color type " +
                       std::to_string(static_cast<int>(fillColorType)) + ". Cannot bind fill color uniform");
  }

  if (subroutines.size()) {
    activeShader->setSubroutines(subroutines);
  }

  activeShader->setUniformAttribute("uViewProjMatrix", _ctx->getViewProjMatrix().getDataArrayRef());
}

void PointMark::_updateRenderPropertyGpuResources(const QueryRendererContext* ctx,
                                                  const std::set<GpuId>& usedGpus,
                                                  const std::set<GpuId>& unusedGpus) {
  x.initGpuResources(ctx, usedGpus, unusedGpus);
  y.initGpuResources(ctx, usedGpus, unusedGpus);
  z.initGpuResources(ctx, usedGpus, unusedGpus);
  size.initGpuResources(ctx, usedGpus, unusedGpus);
  opacity.initGpuResources(ctx, usedGpus, unusedGpus);
  id.initGpuResources(ctx, usedGpus, unusedGpus);
  fillColor.initGpuResources(ctx, usedGpus, unusedGpus);
  fillOpacity.initGpuResources(ctx, usedGpus, unusedGpus);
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
    ShaderUtils::bindViewportToShader(renderer, itr->second.shaderPtr, ShaderUtils::ViewportBindMode::HeightWidth);
  }

  _bindUniformProperties(itr->second.shaderPtr.get());

  // TODO(croot): render state stack -- push/pop
  renderer->enable(GL_PROGRAM_POINT_SIZE);

  // TODO(croot): make a wrapper function for changing this point setting in the renderer? Or automatically set this for
  // every gl context?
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
