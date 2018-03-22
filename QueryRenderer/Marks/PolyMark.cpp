#include "PolyMark.h"
#include "shaders/polyTemplate_vert.h"
#include "shaders/polyTemplate_frag.h"
#include "shaders/lineTemplate_vert.h"
#include "shaders/lineTemplate_geom.h"
#include "shaders/lineTemplate_frag.h"
#include "../Utils/ShaderUtils.h"
#include "../Projections/Projection.h"
#include "../Utils/ProfUtils.h"
#include "../Data/QueryPolyDataTable.h"
#include <Rendering/Renderer/GL/GLRenderer.h>
#include <Rendering/Renderer/GL/GLResourceManager.h>
#include <Shared/scope.h>
#include <regex>

#define DISABLE_RENDER_GROUPS 0

using namespace gl;

namespace QueryRenderer {

using ::Rendering::GL::GLRenderer;
using ::Rendering::GL::GLResourceManagerShPtr;
using ::Rendering::GL::Resources::GLIndexBufferShPtr;
using ::Rendering::GL::Resources::VboLayoutAttrToShaderAttrMap;
using rapidjson::Value;

struct PolyMarkProjectionPolicy {
  static void UpdateShader(std::string& markShaderSrc,
                           const ProjectionShaderShPtr& xProjectionShaderSrcPtr,
                           const ProjectionShaderShPtr& yProjectionShaderSrcPtr) {
    auto declFuncRange = ShaderUtils::getGLSLFunctionBounds(markShaderSrc, std::string(DeclFuncNameStr));
    auto yDeclStr = xProjectionShaderSrcPtr->getDecl();
    markShaderSrc.insert(declFuncRange.begin(), yDeclStr.begin(), yDeclStr.end());

    auto xDeclStr = yProjectionShaderSrcPtr->getDecl();
    markShaderSrc.insert(declFuncRange.begin(), xDeclStr.begin(), xDeclStr.end());

    Projection::updateShaderFunction(markShaderSrc, "projectx", "inTx", xProjectionShaderSrcPtr);
    Projection::updateShaderFunction(markShaderSrc, "projecty", "inTy", yProjectionShaderSrcPtr);
  }

  static constexpr char DeclFuncNameStr[] = "projectx";
};
constexpr char PolyMarkProjectionPolicy::DeclFuncNameStr[];

PolyMark::PolyMark(const Value& obj, const rapidjson::Pointer& objPath, const QueryRendererContextShPtr& ctx)
    : BaseMark(GeomType::POLYS, ctx, obj, objPath, QueryDataTableBaseType::POLY, true),
      x(this, "x", ctx),
      y(this, "y", ctx),
      // z(this, "z", ctx),

      opacity(this, "opacity", ctx),
      fillColor(this, "fillColor", ctx, true, false),
      fillOpacity(this, "fillOpacity", ctx),
      strokeColor(this, "strokeColor", ctx, true, false),
      strokeWidth(this, "strokeWidth", ctx),
      strokeOpacity(this, "strokeOpacity", ctx),
      lineJoin(this,
               "lineJoin",
               QueryDataType::LINE_JOIN_ENUM,
               ctx,
               false,
               true,
               false,
               convertStringToLineJoinEnum),  // lineJoin, do not support scales at first
      miterLimit(this, "miterLimit", ctx, false),

      // TODO(croot): let's log a warning and continue onwards if
      // hit testing is asked for, but the input sql data doesn't
      // have an id.
      id(this, "id", ctx, false),
      _usedProps({&x, &y, &opacity, &fillColor, &fillOpacity}),
      _usedStrokeProps({&x, &y, &opacity, &strokeColor, &strokeWidth, &strokeOpacity, &lineJoin, &miterLimit}) {
  if (_ctx->doHitTest()) {
    _usedProps.insert(&id);
    _usedStrokeProps.insert(&id);
  }
  // TODO(croot): add z to props when doDepthTest() is true

  _initPropertiesFromJSONObj(obj, objPath, true, true);
  _initGpuResources(_ctx.get(), true);
  _jsonPath = objPath;
  _updateShader();
}

PolyMark::~PolyMark() {}

std::set<const BaseRenderProperty*> PolyMark::_getUsedProps() const {
  std::set<const BaseRenderProperty*> rtn = {// TODO(croot) add z
                                             &x,
                                             &y,
                                             &opacity,
                                             &fillColor,
                                             &fillOpacity,
                                             &strokeColor,
                                             &strokeWidth,
                                             &strokeOpacity,
                                             &lineJoin,
                                             &miterLimit};
  if (_ctx->doHitTest()) {
    rtn.insert(&id);
  }
  return rtn;
}

void PolyMark::_initPropertiesFromJSONObj(const Value& obj,
                                          const rapidjson::Pointer& objPath,
                                          const bool dataChanged,
                                          const bool init) {
  // TODO(croot): move "properties" to a const somewhere
  std::string propertiesProp = "properties";

  Value::ConstMemberIterator mitr;

  RUNTIME_EX_ASSERT(
      (mitr = obj.FindMember(propertiesProp.c_str())) != obj.MemberEnd(),
      RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getUserWidgetIds(), obj, "poly mark objects must have a \"" + propertiesProp + "\" property."));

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
    const auto objEnumCheck = BaseMark::validateEnumPropFunc(*this);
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
        propObj, &x, _xJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this, &propObj](const Value& jsonval) {
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              _ctx->getUserWidgetIds(), propObj, "\"" + x.getName() + "\" mark property must exist for poly marks."));
        });

    initPropFunc(
        propObj, &y, _yJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this, &propObj](const Value& jsonval) {
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              _ctx->getUserWidgetIds(), propObj, "\"" + y.getName() + "\" mark property must exist for poly marks."));
        });

    // TODO(croot): support "z"

    const bool preDoFill = _doFill();
    const bool preDoStroke = _doStroke();

    initPropFunc(propObj, &opacity, _opacityJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this](const Value&) {
      opacity.initializeValue(1.0f);
    });

    initPropFunc(
        propObj, &fillColor, _fillColorJsonPath, objColorCheck, nullptr, nullptr, nullptr, [this](const Value&) {
          fillColor.initializeValue(::Rendering::Colors::ColorUnion(0.0f, 0.0f, 0.0f, 1.0f));
        });

    initPropFunc(
        propObj, &fillOpacity, _fillOpacityJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this](const Value&) {
          fillOpacity.initializeValue(1.0f);
        });

    // validate the opacities with accumulation rendering
    // opacity/fillOpacity must be a uniform set to 1.0 if accumulation
    // is activated on the fillColor
    // TODO(croot): use opacity as a weight when accumulating
    // NOTE: as of 02/22/2018, accumulation rendering has not been activated
    // for polys, but leaving the following check preemptively.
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

    if (_doFill() != preDoFill) {
      setShaderDirty();
    }

    initPropFunc(
        propObj, &strokeWidth, _strokeWidthJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this](const Value&) {
          strokeWidth.initializeValue(0);
        });

    initPropFunc(propObj, &lineJoin, _lineJoinJsonPath, objEnumCheck, nullptr, nullptr, nullptr, [this](const Value&) {
      lineJoin.initializeValue(static_cast<int>(LineJoinType::MITER));
    });

    initPropFunc(
        propObj, &miterLimit, _miterLimitJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this](const Value&) {
          // set default miterLimit to 10.0
          miterLimit.initializeValue(10.0);
        });

    initPropFunc(
        propObj, &strokeColor, _strokeColorJsonPath, objColorCheck, nullptr, nullptr, nullptr, [this](const Value&) {
          strokeColor.initializeValue(::Rendering::Colors::ColorUnion(1.0f, 1.0f, 1.0f, 1.0f));
        });

    initPropFunc(
        propObj, &strokeOpacity, _strokeOpacityJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this](const Value&) {
          strokeOpacity.initializeValue(1.0f);
        });

    if (_doStroke() != preDoStroke) {
      setShaderDirty();
    }

    BaseMark::initIdPropertyFromJSONObj(*this, id, _idJsonPath, dataChanged, propObj);

    if (init || dataChanged) {
      _updateProps(_getUsedProps());
    }
  }
}

void PolyMark::_buildShaderSrc(std::vector<std::string>& shaderSrcs,
                               std::vector<BaseRenderProperty*>& props,
                               const std::string& ssboName,
                               const std::string& ssboInstanceName) {
  // update all the types first
  for (auto& prop : props) {
    for (auto& shaderSrc : shaderSrcs) {
      ShaderUtils::setRenderPropertyTypeInShaderSrc(*prop, shaderSrc);
    }
  }

  // TODO(croot): support per vertex colors?
  bool usePerVertColor = false;
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(shaderSrc, "<usePerVertColor>", std::to_string(usePerVertColor));
  }

  // TODO(scb): support per vertex opacity?
  bool usePerVertOpacity = false;
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(shaderSrc, "<usePerVertOpacity>", std::to_string(usePerVertOpacity));
  }

  // TODO(scb): support per vertex fill opacity?
  bool usePerVertFillOpacity = false;
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(shaderSrc, "<usePerVertFillOpacity>", std::to_string(usePerVertFillOpacity));
  }

  // TODO(croot): support per vertex widths?
  bool usePerVertWidth = false;
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(shaderSrc, "<usePerVertWidth>", std::to_string(usePerVertWidth));
  }

  // TODO(scb): support per vertex stroke opacity?
  bool usePerVertStrokeOpacity = false;
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(shaderSrc, "<usePerVertStrokeOpacity>", std::to_string(usePerVertStrokeOpacity));
  }

  bool useSSBO = (_ssboProps.size() > 0);
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(shaderSrc, "<useSSBO>", std::to_string(useSSBO));
  }

  for (auto& prop : _vboProps) {
    for (auto& shaderSrc : shaderSrcs) {
      ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(*prop, shaderSrc, false);
    }
  }

  for (auto& prop : _ssboProps) {
    for (auto& shaderSrc : shaderSrcs) {
      ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(*prop, shaderSrc, false);
    }
  }

  for (auto& prop : _uniformProps) {
    for (auto& shaderSrc : shaderSrcs) {
      ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(*prop, shaderSrc, true);
    }
  }

  bool useUniformId = true;
  bool usePerVertId = false;

  if (_ctx->doHitTest()) {
    props.push_back(&id);
    useUniformId = false;
  }

  if (hasProjection()) {
    const auto projectionPtr = getProjection();
    RUNTIME_EX_ASSERT(projectionPtr, "Poly mark references projection but no projection object was found.");
    projectionPtr->updateShader(shaderSrcs[0], PolyMarkProjectionPolicy());
  }

  for (auto& shaderSrc : shaderSrcs) {
    ShaderUtils::setRenderPropertyTypeInShaderSrc(id, shaderSrc);
    ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(id, shaderSrc, useUniformId);
    boost::replace_first(shaderSrc, "<usePerVertId>", std::to_string(usePerVertId));
  }

  QueryShaderStorageBufferShPtr ssbo;
  if (useSSBO) {
    // double check the uniform buffer's shader block layout
    // matches that in the shader
    CHECK(_dataPtr && _dataPtr->getBaseType() == QueryDataTableBaseType::POLY);
    ssbo = (_perGpuData.size() ? (*_ssboProps.begin())->getSsboPtr(_perGpuData.begin()->first) : nullptr);
    CHECK(ssbo);

    auto glSsbo = ssbo->getGLShaderStorageBufferPtr();
    CHECK(glSsbo->getNumBufferLayouts() == 1);
    auto shaderBlockLayout = glSsbo->getBufferLayoutAtIndex(0);

    std::string shaderBlockCode = shaderBlockLayout->buildShaderBlockCode(
        ssboName, ssboInstanceName, ::Rendering::GL::Resources::StorageQualifier::BUFFER);

    std::string propName;
    std::string colName;
    for (auto& prop : _ssboProps) {
      propName = prop->getName();
      colName = prop->getDataColumnName();
      CHECK(colName.length() > 0) << "prop " << propName << " isn't initialized with buffer data";

      for (auto& shaderSrc : shaderSrcs) {
        boost::replace_first(shaderSrc, "<" + ssboInstanceName + ">", shaderBlockCode);
        boost::replace_all(shaderSrc,
                           ssboInstanceName + "[iSSBOIndex].<" + propName + ">",
                           ssboInstanceName + "[iSSBOIndex]." + colName);
      }
    }
  }

  // now insert any additional functionality
  std::unordered_map<std::string, BaseScale*>::iterator itr;

  std::string funcName, propName, propFuncName;
  ShaderUtils::str_itr_range funcRange;

  for (auto prop : props) {
    propName = prop->getName();
    propFuncName = prop->getGLSLFunc();

    addProjectionFuncToProp(propName, propFuncName);

    std::regex funcRegex(propFuncName + "\\((\\s*[\\w\\[\\].<>]*\\s*)\\)");
    const ScaleRefShPtr& scalePtr = prop->getScaleReference();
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
      std::string scaleCode = scalePtr->getGLSLCode(suffix);
      std::string domainType = scalePtr->getDomainGLSLTypeName(suffix);
      funcName = scalePtr->getScaleGLSLFuncName(suffix);

      bool found = false;
      for (auto& shaderSrc : shaderSrcs) {
        if (!shaderSrc.length()) {
          continue;
        }

        funcRange = ShaderUtils::getGLSLFunctionBounds(shaderSrc, propFuncName);
        if (!funcRange.empty()) {
          found = true;

          boost::replace_range(shaderSrc, funcRange, scaleCode);

          if (prop->isDecimal()) {
            if (*prop->getOutTypeGL() == *scalePtr->getDomainTypeGL()) {
              shaderSrc = std::regex_replace(
                  shaderSrc, funcRegex, funcName + "(convertDecimalToDouble($1, " + propName + "_ExpScale))");
            } else {
              shaderSrc = std::regex_replace(
                  shaderSrc,
                  funcRegex,
                  funcName + "(" + domainType + "(convertDecimalToDouble($1, " + propName + "_ExpScale)))");
            }
          } else {
            if (*prop->getInTypeGL() == *scalePtr->getDomainTypeGL()) {
              boost::replace_all(shaderSrc, propFuncName + "(", funcName + "(");
            } else {
              shaderSrc = std::regex_replace(shaderSrc, funcRegex, funcName + "(" + domainType + "($1))");
            }
          }
        }
      }

      RUNTIME_EX_ASSERT(
          found,
          std::string(*this) + ": Cannot find a properly defined \"" + propFuncName + "\" function in the shader.");
    } else if (prop->isDecimal()) {
      for (auto& shaderSrc : shaderSrcs) {
        shaderSrc = std::regex_replace(shaderSrc, funcRegex, "convertDecimalToDouble($1, " + propName + "_ExpScale)");
      }
    }
  }

  // TODO(croot): Make thread safe?
}

bool PolyMark::_doFill() {
  return (fillColor.isDataDriven() || fillColor.getUniformValue().opacity() > 0) &&
         (fillOpacity.isDataDriven() || fillOpacity.getUniformValue() > 0) &&
         (opacity.isDataDriven() || opacity.getUniformValue() > 0);
}

bool PolyMark::_doStroke() {
  return (strokeWidth.isDataDriven() || strokeWidth.getUniformValue() > 0) &&
         (strokeColor.isDataDriven() || strokeColor.getUniformValue().opacity() > 0) &&
         (strokeOpacity.isDataDriven() || strokeOpacity.getUniformValue() > 0) &&
         (opacity.isDataDriven() || opacity.getUniformValue() > 0);
}

void PolyMark::_updateShader() {
  if (!_shaderDirty || !_perGpuData.size() || _isEmpty) {
    // early out
    return;
  }

  std::vector<std::string> polyShaders, lineShaders;
  bool doFill = _doFill();
  if (doFill) {
    polyShaders = {PolyTemplate_Vert::source, PolyTemplate_Frag::source};

    std::vector<BaseRenderProperty*> fillProps = {&x, &y, &opacity, &fillColor, &fillOpacity};
    _buildShaderSrc(polyShaders, fillProps, "PolyData", "polyData");
  }

  bool doStroke = _doStroke();
  if (doStroke) {
    lineShaders = {LineTemplate_Vert::source, LineTemplate_Frag::source, LineTemplate_Geom::source};

    std::vector<BaseRenderProperty*> strokeProps = {
        &x, &y, &opacity, &strokeColor, &strokeWidth, &strokeOpacity, &lineJoin, &miterLimit};
    _buildShaderSrc(lineShaders, strokeProps, "LineData", "lineData");
  }

  // now build the shader object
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

    if (doFill) {
      itr.second.shaderPtr = rsrcMgr->createShader(ShaderUtils::addShaderExtensionAndPreprocessorInfo(polyShaders[0]),
                                                   ShaderUtils::addShaderExtensionAndPreprocessorInfo(polyShaders[1]));
    } else {
      itr.second.shaderPtr.reset();
    }

    if (doStroke) {
      itr.second.strokeShaderPtr =
          rsrcMgr->createShader(ShaderUtils::addShaderExtensionAndPreprocessorInfo(lineShaders[0]),
                                ShaderUtils::addShaderExtensionAndPreprocessorInfo(lineShaders[1]),
                                ShaderUtils::addShaderExtensionAndPreprocessorInfo(lineShaders[2]));
    } else {
      itr.second.strokeShaderPtr.reset();
    }

    // TODO(croot): should check the shader block layout attached
    // to the uniform buffer with that in the shader when the GLShader
    // is fixed to parse the shader code to add uniform interface block
    // attrs in the order they're defined in the shader because there
    // doesn't seem to be an opengl api to get those in order.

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

void PolyMark::_buildAttrMap(const GpuId& gpuId,
                             const BaseMark::PropMap& vboProps,
                             ::Rendering::GL::Resources::GLShader* activeShader,
                             ::Rendering::GL::Resources::VboLayoutAttrToShaderAttrMap& attrMap) {
  int cnt = 0;
  int vboSize = 0;
  int itrSize = 0;
  for (auto& itr : vboProps) {
    if (!activeShader->hasVertexAttribute(itr->getName())) {
      continue;
    }

    cnt++;
    itrSize = itr->size(gpuId);
    if (cnt == 1) {
      vboSize = itrSize;
    } else {
      RUNTIME_EX_ASSERT(itrSize == vboSize,
                        "Invalid poly mark. The sizes of the vertex buffer attributes do not match for gpuId " +
                            std::to_string(gpuId) + ". " + std::to_string(vboSize) + "!=" + std::to_string(itrSize));
    }

    itr->addToVboAttrMap(gpuId, attrMap);
  }
}

void PolyMark::_buildFillVAO(const GpuId& gpuId,
                             ::Rendering::GL::GLRenderer* renderer,
                             ::Rendering::GL::GLResourceManagerShPtr& rsrcMgr,
                             PerGpuData& gpuData) {
  VboLayoutAttrToShaderAttrMap attrMap;
  _buildAttrMap(gpuId, _vboProps, gpuData.shaderPtr.get(), attrMap);
  gpuData.vaoPtr = rsrcMgr->createVertexArray(attrMap, nullptr);
}

void PolyMark::_buildStrokeVAO(const GpuId& gpuId,
                               ::Rendering::GL::GLRenderer* renderer,
                               ::Rendering::GL::GLResourceManagerShPtr& rsrcMgr,
                               PerGpuData& gpuData) {
  VboLayoutAttrToShaderAttrMap attrMap;
  _buildAttrMap(gpuId, _vboProps, gpuData.strokeShaderPtr.get(), attrMap);
  gpuData.strokeVaoPtr = rsrcMgr->createVertexArray(attrMap, nullptr);
}

void PolyMark::_bindUniformProperties(::Rendering::GL::Resources::GLShader* activeShader,
                                      const std::set<const BaseRenderProperty*>& props,
                                      const bool isFillPass) {
  std::unordered_map<std::string, std::string> subroutines;

  for (auto prop : _vboProps) {
    if (props.find(prop) != props.end() && activeShader->hasVertexAttribute(prop->getName())) {
      const ScaleRefShPtr& scalePtr = prop->getScaleReference();
      if (scalePtr != nullptr) {
        scalePtr->bindUniformsToRenderer(activeShader, subroutines, "_" + prop->getName());
      }
    }
  }

  for (auto prop : _ssboProps) {
    if (props.find(prop) != props.end()) {
      const ScaleRefShPtr& scalePtr = prop->getScaleReference();
      if (scalePtr != nullptr && activeShader->hasShaderStorageBlockAttribute(prop->getDataColumnName())) {
        scalePtr->bindUniformsToRenderer(activeShader, subroutines, "_" + prop->getName());
      }
    }
  }

  for (auto prop : _uniformProps) {
    if (props.find(prop) != props.end() && activeShader->hasUniformAttribute(prop->getName())) {
      const ScaleRefShPtr& scalePtr = prop->getScaleReference();
      if (scalePtr != nullptr) {
        scalePtr->bindUniformsToRenderer(activeShader, subroutines, "_" + prop->getName());
      }

      if (activeShader->hasUniformAttribute(prop->getName())) {
        prop->bindUniformToRenderer(activeShader, prop->getName());
      }
    }
  }

  for (auto prop : _decimalProps) {
    if (props.find(prop) != props.end()) {
      prop->bindUniformScaleToRenderer(activeShader);
    }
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

  ::Rendering::Colors::ColorType colorType;
  // Note that some GLSL compilers do not optimize out all subroutines. Here we check to see if the unpackColor
  // subroutine still exists in the shader.
  bool unpackColor;
  if (isFillPass) {
    colorType = fillColor.getColorType();
    unpackColor = fillColor.isColorPacked() || activeShader->hasSubroutine("unpackColor");
  } else {
    colorType = strokeColor.getColorType();
    unpackColor = strokeColor.isColorPacked() || activeShader->hasSubroutine("unpackColor");
  }

  switch (colorType) {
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
                       std::to_string(static_cast<int>(colorType)) + ". Cannot bind fill color uniform");
  }

  if (subroutines.size()) {
    activeShader->setSubroutines(subroutines);
  }

  activeShader->setUniformAttribute("uViewProjMatrix", _ctx->getViewProjMatrix().getDataArrayRef());
}

void PolyMark::_updateRenderPropertyGpuResources(const QueryRendererContext* ctx,
                                                 const std::set<GpuId>& usedGpus,
                                                 const std::set<GpuId>& unusedGpus) {
  x.initGpuResources(ctx, usedGpus, unusedGpus);
  y.initGpuResources(ctx, usedGpus, unusedGpus);
  // z.initGpuResources(ctx, usedGpus, unusedGpus);
  id.initGpuResources(ctx, usedGpus, unusedGpus);
  opacity.initGpuResources(ctx, usedGpus, unusedGpus);
  fillColor.initGpuResources(ctx, usedGpus, unusedGpus);
  fillOpacity.initGpuResources(ctx, usedGpus, unusedGpus);
  strokeColor.initGpuResources(ctx, usedGpus, unusedGpus);
  strokeWidth.initGpuResources(ctx, usedGpus, unusedGpus);
  strokeOpacity.initGpuResources(ctx, usedGpus, unusedGpus);
  lineJoin.initGpuResources(ctx, usedGpus, unusedGpus);
  miterLimit.initGpuResources(ctx, usedGpus, unusedGpus);
}

bool PolyMark::draw(::Rendering::GL::GLRenderer* renderer, const GpuId& gpuId) {
  // NOTE: shader should have been updated before calling this
  auto itr = _perGpuData.find(gpuId);
  if (itr == _perGpuData.end() || _isEmpty) {
    return false;
  }

  START_RENDERER_TIMER(draw_timer);

  RootPerGpuDataShPtr qrmGpuData = itr->second.getRootPerGpuData();
  CHECK(qrmGpuData);

  ::Rendering::Renderer* rndr = qrmGpuData->rendererPtr.get();
  CHECK(rndr == renderer);

  CHECK(_dataPtr);
  QueryPolyDataTableShPtr polyTable = std::dynamic_pointer_cast<BaseQueryPolyDataTable>(_dataPtr);
  if (!polyTable) {
    auto sqlTable = std::dynamic_pointer_cast<SqlQueryPolyDataTableJSON>(_dataPtr);
    CHECK(sqlTable);
    polyTable = sqlTable->getPolyCacheTable();
  }
  CHECK(polyTable);

  ::Rendering::GL::Resources::GLShaderStorageBufferShPtr ssbo;
  // PropMap_by_Name& uboPropLookup = _uboProps.get<BaseMark::PropertyName>();

  const auto currEnableDepth = renderer->getAttr<bool>(GL_DEPTH_TEST);
  const auto currClearDepth = renderer->getAttr<float>(GL_DEPTH_CLEAR_VALUE);
  const auto currDepthFunc = renderer->getAttr<GLenum>(GL_DEPTH_FUNC);

  ScopeGuard const depthtestScopeGuard = [=] {
    renderer->setEnabled(GL_DEPTH_TEST, currEnableDepth);
    renderer->setDepthFunc(currDepthFunc);
    renderer->setClearDepth(currClearDepth);
  };

  renderer->setClearDepth(0.0f);
  renderer->setDepthFunc(GL_GEQUAL);
  renderer->clearDepth();

  if (itr->second.shaderPtr) {
    CHECK(itr->second.vaoPtr);

    // now bind the shader
    renderer->bindShader(itr->second.shaderPtr);

    if (hasProjection()) {
      ShaderUtils::bindViewportToShader(renderer, itr->second.shaderPtr, ShaderUtils::ViewportBindMode::HeightWidth);
    }

    // NOTE: the ibo will be bound with the vao object
    renderer->bindVertexArray(itr->second.vaoPtr);
    _bindUniformProperties(itr->second.shaderPtr.get(), _usedProps, true);

    auto indvbo_polys = polyTable->getGLIndirectDrawVertexBuffer_polys(gpuId).lock();
    auto indvbo_bounds = polyTable->getGLIndirectDrawVertexBuffer_bounds(gpuId).lock();
    CHECK(indvbo_polys && indvbo_bounds);

    const RowsAndPolysPerRenderGroup& rowsAndPolysPerRenderGroup = polyTable->getRowsAndPolysPerRenderGroup();

    if (_ssboProps.size()) {
      // the same ssbo should be used for all ssbo props, so only need to grab
      // from first one
      ssbo = (*_ssboProps.begin())->getSsboPtr(gpuId)->getGLShaderStorageBufferPtr();
      CHECK(ssbo);
      CHECK(ssbo->numItems() == indvbo_bounds->numItems());

      renderer->bindShaderStorageBuffer(ssbo);
      itr->second.shaderPtr->bindShaderStorageBufferToBlock("PolyData", ssbo);
    }

    const auto numPolys = indvbo_bounds->numItems();
    itr->second.shaderPtr->setUniformAttribute("totalNumPolys", static_cast<int>(numPolys));

    START_RENDERER_TIMER(polys_timer);

    // start stencil-then-cover
    _configureRendererForStencilThenCoverStage(renderer, kStencilThenCoverStage_Start);

// do we have any render groups?
#if DISABLE_RENDER_GROUPS
    if (false) {
#else
    if (rowsAndPolysPerRenderGroup.size()) {
#endif
      //
      // stencil-then-cover each render group in turn
      //

      int polyFanStart = 0, boundsStart = 0;
      for (const auto& rp : rowsAndPolysPerRenderGroup) {
        // how many polys and bounds in this group
        int numBounds = rp.second.first;
        int numPolyFans = rp.second.second;
        CHECK_GE(numBounds, 1);
        CHECK_GE(numPolyFans, 1);

        // stencil mode
        _configureRendererForStencilThenCoverStage(renderer, kStencilThenCoverStage_Stencil);

        // draw poly fans of this group
        renderer->bindIndirectDrawBuffer(indvbo_polys);
        renderer->drawIndirectVertexBuffers(GL_TRIANGLE_FAN, polyFanStart, numPolyFans);
        polyFanStart += numPolyFans;

        // cover mode
        _configureRendererForStencilThenCoverStage(renderer, kStencilThenCoverStage_Cover);

        // set SSBO index base
        itr->second.shaderPtr->setUniformAttribute("uSSBOIndexBase", boundsStart);

        // draw bounds quads of this group
        renderer->bindIndirectDrawBuffer(indvbo_bounds);
        renderer->drawIndirectVertexBuffers(GL_TRIANGLE_FAN, boundsStart, numBounds);
        boundsStart += numBounds;
      }
    } else {
      //
      // no render groups defined
      // just render all the polys and bounds in one pass
      // this may result in overlap artefacts
      //

      // stencil mode
      _configureRendererForStencilThenCoverStage(renderer, kStencilThenCoverStage_Stencil);

      // draw poly fans of this group
      renderer->bindIndirectDrawBuffer(indvbo_polys);
      renderer->drawIndirectVertexBuffers(GL_TRIANGLE_FAN);

      // cover mode
      _configureRendererForStencilThenCoverStage(renderer, kStencilThenCoverStage_Cover);

      // set SSBO index base
      itr->second.shaderPtr->setUniformAttribute("uSSBOIndexBase", (int)0);

      // draw bounds quads of this group
      renderer->bindIndirectDrawBuffer(indvbo_bounds);
      renderer->drawIndirectVertexBuffers(GL_TRIANGLE_FAN);
    }

    // end stencil-then-cover
    _configureRendererForStencilThenCoverStage(renderer, kStencilThenCoverStage_Finish);

    STOP_RENDERER_TIMER(polys_timer, renderer, INFO, "draw(polys)");
  }

  // now draw outlines

  if (itr->second.strokeShaderPtr) {
    // reset the ubo to null and re-grab if there are stroke-related props in it
    ssbo = nullptr;

    CHECK(itr->second.strokeVaoPtr);

    // now bind the shader
    renderer->bindShader(itr->second.strokeShaderPtr);

    // set the viewport in the shader, the viewport is needed
    // to do screen-space line widths
    ShaderUtils::bindViewportToShader(renderer, itr->second.strokeShaderPtr, ShaderUtils::ViewportBindMode::All);

    // NOTE: the ibo will be bound with the vao object
    renderer->bindVertexArray(itr->second.strokeVaoPtr);
    _bindUniformProperties(itr->second.strokeShaderPtr.get(), _usedStrokeProps, false);

    auto indvbo_lines = polyTable->getGLIndirectDrawVertexBuffer_lines(gpuId).lock();
    CHECK(indvbo_lines);
    renderer->bindIndirectDrawBuffer(indvbo_lines);

    if (_ssboProps.size()) {
      // the same SSBO should be used for all SSBO props, so only need to grab
      // from first one
      ssbo = (*_ssboProps.begin())->getSsboPtr(gpuId)->getGLShaderStorageBufferPtr();
      CHECK(ssbo);
      CHECK(ssbo->numItems() == indvbo_lines->numItems());

      renderer->bindShaderStorageBuffer(ssbo);
      itr->second.strokeShaderPtr->bindShaderStorageBufferToBlock("LineData", ssbo);
      itr->second.strokeShaderPtr->setUniformAttribute("uSSBOIndexBase", (int)0);
    }

    auto numItems = indvbo_lines->numItems();
    itr->second.strokeShaderPtr->setUniformAttribute<int>("totalNumItems", static_cast<int>(numItems));

    START_RENDERER_TIMER(lines_timer);

    renderer->enable(GL_DEPTH_TEST);

    renderer->drawIndirectVertexBuffers(GL_LINE_STRIP_ADJACENCY);

    STOP_RENDERER_TIMER(lines_timer, renderer, INFO, "draw(lines)");
  }

  STOP_RENDERER_TIMER(draw_timer, renderer, INFO, "draw");

  return true;
}

PolyMark::operator std::string() const {
  return "PolyMark " + to_string(_ctx->getUserWidgetIds());
}

void PolyMark::_configureRendererForStencilThenCoverStage(::Rendering::GL::GLRenderer* renderer,
                                                          StencilThenCoverStage eStencilThenCoverStage) {
  switch (eStencilThenCoverStage) {
    case kStencilThenCoverStage_Start: {
      renderer->enable(GL_STENCIL_TEST);
      renderer->clearStencilAttachment(0);
    } break;
    case kStencilThenCoverStage_Stencil: {
      renderer->disable(GL_DEPTH_TEST);
      renderer->setStencilFunc(GL_ALWAYS, 1, 1);
      renderer->setStencilOp(GL_INVERT, GL_INVERT, GL_INVERT);
      renderer->setColorMask(false, false, false, false);
    } break;
    case kStencilThenCoverStage_Cover: {
      renderer->enable(GL_DEPTH_TEST);
      renderer->setStencilFunc(GL_EQUAL, 1, 1);
      renderer->setStencilOp(GL_ZERO, GL_ZERO, GL_ZERO);
      renderer->setColorMask(true, true, true, true);
    } break;
    case kStencilThenCoverStage_Finish: {
      renderer->disable(GL_STENCIL_TEST);
    } break;
  }
}

}  // namespace QueryRenderer
