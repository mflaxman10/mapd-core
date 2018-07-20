#include "PolyMark.h"
#include <Rendering/Renderer/GL/GLRenderer.h>
#include <Rendering/Renderer/GL/GLResourceManager.h>
#include <Rendering/ShaderCompiler/Library.h>
#include <Shared/scope.h>
#include <regex>
#include "../Data/QueryPolyDataTable.h"
#include "../Projections/Projection.h"
#include "../Utils/ProfUtils.h"
#include "../Utils/ShaderUtils.h"

using namespace gl;

namespace QueryRenderer {

using rapidjson::Value;
using ::Rendering::GL::GLRenderer;
using ::Rendering::GL::GLResourceManagerShPtr;
using ::Rendering::GL::Resources::GLIndexBufferShPtr;
using ::Rendering::GL::Resources::GLShaderBlockLayout;
using ::Rendering::GL::Resources::VboLayoutAttrToShaderAttrMap;

namespace {
inline std::string getFillBlockName() {
  return "PolyData";
}

inline std::string getStrokeBlockName() {
  return "LineData";
}
}  // namespace

struct PolyMarkProjectionPolicy {
  static void UpdateShader(std::string& markShaderSrc,
                           const ProjectionShaderShPtr& xProjectionShaderSrcPtr,
                           const ProjectionShaderShPtr& yProjectionShaderSrcPtr) {
    auto declFuncRange =
        ShaderUtils::getGLSLFunctionBounds(markShaderSrc, std::string(DeclFuncNameStr));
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
constexpr char PolyMarkProjectionPolicy::DeclFuncNameStr[];

PolyMark::PolyMark(const Value& obj,
                   const rapidjson::Pointer& objPath,
                   const QueryRendererContextShPtr& ctx)
    : BaseMark(GeomType::POLYS, ctx, obj, objPath, QueryDataTableBaseType::POLY, true)
    , _fillColor(this, "fillColor", ctx, true, false)
    , _fillOpacity(this, "fillOpacity", ctx, true, false)
    , _strokeColor(this, "strokeColor", ctx, true, false)
    , _strokeWidth(this, "strokeWidth", ctx)
    , _strokeOpacity(this, "strokeOpacity", ctx)
    , _lineJoin(this,
                "lineJoin",
                QueryDataType::LINE_JOIN_ENUM,
                ctx,
                false,
                true,
                false,
                convertStringToLineJoinEnum)
    ,  // lineJoin, do not support scales at first
    _miterLimit(this, "miterLimit", ctx, false) {
  _usedFillProps = {&_x, &_y, &_opacity, &_fillColor, &_fillOpacity},
  _usedStrokeProps = {&_x,
                      &_y,
                      &_opacity,
                      &_strokeColor,
                      &_strokeWidth,
                      &_strokeOpacity,
                      &_lineJoin,
                      &_miterLimit};

  // TODO(scb): move id management to BaseMark
  if (_ctx->doHitTest()) {
    _usedFillProps.insert(&_id);
    _usedStrokeProps.insert(&_id);
  }
  _usedFillPropsConst.insert(_usedFillProps.begin(), _usedFillProps.end());
  _usedStrokePropsConst.insert(_usedStrokeProps.begin(), _usedStrokeProps.end());
  _initPropertiesFromJSONObj(obj, objPath, true, true);
  _initGpuResources(_ctx.get(), true);
  _jsonPath = objPath;
  _updateShader();
}

PolyMark::~PolyMark() {}

BaseRenderPropertyConstSet PolyMark::_getUsedProps() const {
  BaseRenderPropertyConstSet rtn(_usedFillPropsConst);
  rtn.insert(_usedStrokePropsConst.begin(), _usedStrokePropsConst.end());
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
          _ctx->getUserWidgetIds(),
          obj,
          "poly mark objects must have a \"" + propertiesProp + "\" property."));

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
        propObj,
        &_x,
        _xJsonPath,
        objNumCheck,
        nullptr,
        nullptr,
        nullptr,
        [this, &propObj](const Value& jsonval) {
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              _ctx->getUserWidgetIds(),
              propObj,
              "\"" + _x.getName() + "\" mark property must exist for poly marks."));
        });

    initPropFunc(
        propObj,
        &_y,
        _yJsonPath,
        objNumCheck,
        nullptr,
        nullptr,
        nullptr,
        [this, &propObj](const Value& jsonval) {
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              _ctx->getUserWidgetIds(),
              propObj,
              "\"" + _y.getName() + "\" mark property must exist for poly marks."));
        });

    const bool preDoFill = _doFill();
    const bool preDoStroke = _doStroke();

    initPropFunc(propObj,
                 &_opacity,
                 _opacityJsonPath,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) { _opacity.initializeValue(1.0f); });

    initPropFunc(propObj,
                 &_fillColor,
                 _fillColorJsonPath,
                 objColorCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) {
                   _fillColor.initializeValue(
                       ::Rendering::Colors::ColorUnion(0.0f, 0.0f, 0.0f, 1.0f));
                 });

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
    // NOTE: as of 02/22/2018, accumulation rendering has not been activated
    // for polys, but leaving the following check preemptively.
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

    if (_doFill() != preDoFill) {
      setShaderDirty();
    }

    initPropFunc(propObj,
                 &_strokeWidth,
                 _strokeWidthJsonPath,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) { _strokeWidth.initializeValue(0); });

    initPropFunc(propObj,
                 &_lineJoin,
                 _lineJoinJsonPath,
                 objEnumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) {
                   _lineJoin.initializeValue(static_cast<int>(LineJoinType::MITER));
                 });

    initPropFunc(propObj,
                 &_miterLimit,
                 _miterLimitJsonPath,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) {
                   // set default miterLimit to 10.0
                   _miterLimit.initializeValue(10.0);
                 });

    initPropFunc(propObj,
                 &_strokeColor,
                 _strokeColorJsonPath,
                 objColorCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) {
                   _strokeColor.initializeValue(
                       ::Rendering::Colors::ColorUnion(1.0f, 1.0f, 1.0f, 1.0f));
                 });

    initPropFunc(propObj,
                 &_strokeOpacity,
                 _strokeOpacityJsonPath,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) { _strokeOpacity.initializeValue(1.0f); });

    if (_doStroke() != preDoStroke) {
      setShaderDirty();
    }

    BaseMark::initIdPropertyFromJSONObj(*this, _id, _idJsonPath, dataChanged, propObj);

    if (init || dataChanged) {
      _updateProps(_getUsedProps());
    }
  }
}

void PolyMark::_buildShaderSrc(std::vector<std::string>& shaderSrcs,
                               const BaseRenderPropertyConstSet& props,
                               const std::string& ssboName,
                               const std::string& ssboInstanceName) {
  // update all the types first
  for (const auto& prop : props) {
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
    boost::replace_first(
        shaderSrc, "<usePerVertOpacity>", std::to_string(usePerVertOpacity));
  }

  // TODO(scb): support per vertex fill opacity?
  bool usePerVertFillOpacity = false;
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(
        shaderSrc, "<usePerVertFillOpacity>", std::to_string(usePerVertFillOpacity));
  }

  // TODO(croot): support per vertex widths?
  bool usePerVertWidth = false;
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(shaderSrc, "<usePerVertWidth>", std::to_string(usePerVertWidth));
  }

  // TODO(scb): support per vertex stroke opacity?
  bool usePerVertStrokeOpacity = false;
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(
        shaderSrc, "<usePerVertStrokeOpacity>", std::to_string(usePerVertStrokeOpacity));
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

  boost::replace_first(
      shaderSrcs[0],
      "<colorConvertSubroutines>",
      _ctx->getShaderLibrary()->get("Marks/colorConvertSubroutines.glsl"));

  bool useUniformId = true;
  bool usePerVertId = false;

  if (_ctx->doHitTest()) {
    useUniformId = false;
  }

  if (hasProjection()) {
    const auto projectionPtr = getProjection();
    RUNTIME_EX_ASSERT(
        projectionPtr,
        "Poly mark references projection but no projection object was found.");
    projectionPtr->updateShader(shaderSrcs[0], PolyMarkProjectionPolicy());
  }

  for (auto& shaderSrc : shaderSrcs) {
    ShaderUtils::setRenderPropertyTypeInShaderSrc(_id, shaderSrc);
    ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(_id, shaderSrc, useUniformId);
    boost::replace_first(shaderSrc, "<usePerVertId>", std::to_string(usePerVertId));
  }

  QueryShaderStorageBufferShPtr ssbo;
  if (useSSBO) {
    // double check the uniform buffer's shader block layout
    // matches that in the shader
    CHECK(_dataPtr && _dataPtr->getBaseType() == QueryDataTableBaseType::POLY);
    ssbo = (_perGpuData.size()
                ? (*_ssboProps.begin())->getSsboPtr(_perGpuData.begin()->first)
                : nullptr);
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
      CHECK(colName.length() > 0)
          << "prop " << propName << " isn't initialized with buffer data";

      for (auto& shaderSrc : shaderSrcs) {
        boost::replace_first(shaderSrc, "<" + ssboInstanceName + ">", shaderBlockCode);
        boost::replace_all(shaderSrc,
                           ssboInstanceName + "[iSSBOIndex].<" + propName + ">",
                           ssboInstanceName + "[iSSBOIndex]." + colName);
      }
    }
  }

  // Inject scale code as needed and handle projections
  BaseMark::_insertFeatureCodeInShaderSrcs(shaderSrcs, props);

  // TODO(croot): Make thread safe?
}

void PolyMark::_dataRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr) {
  if (!_shaderDirty && _perGpuData.size() &&
      (refEventType == RefEventType::UPDATE || refEventType == RefEventType::REPLACE)) {
    auto dataPtr = std::dynamic_pointer_cast<BaseQueryDataTableSQLJSON>(refObjPtr);
    if (dataPtr) {
      auto ssboLayout = dataPtr->getSsboQueryDataLayout();

      auto checkForDirtyShader = [this, &ssboLayout](const GLShader* shader,
                                                     const std::string& blockName) {
        if (shader->hasShaderStorageBlock(blockName)) {
          if (!ssboLayout) {
            setShaderDirty();
          } else {
            auto shaderBlock = shader->getShaderStorageBlockLayout(blockName);
            CHECK(shaderBlock);
            CHECK(ssboLayout->hasBeenConverted());
            auto glbufferlayout = std::dynamic_pointer_cast<GLShaderBlockLayout>(
                ssboLayout->getBufferLayout());
            CHECK(glbufferlayout);
            if (*shaderBlock != *(glbufferlayout)) {
              setShaderDirty();
            }
          }
        } else if (ssboLayout && ssboLayout->numAttributes() > 0) {
          setShaderDirty();
        }
      };

      // NOTE: all shader ptrs should be the same on all gpus, so we only need to grab the
      // shaders from the first one.
      auto itr = _perGpuData.begin();
      if (itr->second.shaderPtr) {
        checkForDirtyShader(itr->second.shaderPtr.get(), getFillBlockName());
      }
      if (!_shaderDirty && itr->second.strokeShaderPtr) {
        checkForDirtyShader(itr->second.strokeShaderPtr.get(), getStrokeBlockName());
      }
    }
  }
}

bool PolyMark::_doFill() {
  return (_fillColor.isDataDriven() || _fillColor.getUniformValue().opacity() > 0) &&
         (_fillOpacity.isDataDriven() || _fillOpacity.getUniformValue() > 0) &&
         (_opacity.isDataDriven() || _opacity.getUniformValue() > 0);
}

bool PolyMark::_doStroke() {
  return (_strokeWidth.isDataDriven() || _strokeWidth.getUniformValue() > 0) &&
         (_strokeColor.isDataDriven() || _strokeColor.getUniformValue().opacity() > 0) &&
         (_strokeOpacity.isDataDriven() || _strokeOpacity.getUniformValue() > 0) &&
         (_opacity.isDataDriven() || _opacity.getUniformValue() > 0);
}

void PolyMark::_updateShader() {
  if (!_shaderDirty || !_perGpuData.size() || _isEmpty || !_ctx->isReadyForRender()) {
    // early out
    return;
  }

  std::vector<std::string> polyShaders, lineShaders;
  bool doFill = _doFill();
  ::Rendering::ShaderCompiler::LibraryShPtr library = _ctx->getShaderLibrary();
  if (doFill) {
    polyShaders = {library->get("Marks/polyTemplate.vert"),
                   library->get("Marks/polyTemplate.frag")};

    _buildShaderSrc(polyShaders, _usedFillPropsConst, getFillBlockName(), "polyData");
  }

  bool doStroke = _doStroke();
  if (doStroke) {
    lineShaders = {library->get("Marks/lineTemplate.vert"),
                   library->get("Marks/lineTemplate.frag"),
                   library->get("Marks/lineTemplate.geom")};

    _buildShaderSrc(lineShaders, _usedStrokePropsConst, getStrokeBlockName(), "lineData");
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
      itr.second.shaderPtr = rsrcMgr->createShader(
          ShaderUtils::addShaderExtensionAndPreprocessorInfo(polyShaders[0]),
          ShaderUtils::addShaderExtensionAndPreprocessorInfo(polyShaders[1]));
    } else {
      itr.second.shaderPtr.reset();
    }

    if (doStroke) {
      itr.second.strokeShaderPtr = rsrcMgr->createShader(
          ShaderUtils::addShaderExtensionAndPreprocessorInfo(lineShaders[0]),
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

void PolyMark::_buildAttrMap(
    const GpuId& gpuId,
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
                        "Invalid poly mark. The sizes of the vertex buffer attributes do "
                        "not match for gpuId " +
                            std::to_string(gpuId) + ". " + std::to_string(vboSize) +
                            "!=" + std::to_string(itrSize));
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
                                      const BaseRenderPropertyConstSet& props,
                                      const bool isFillPass) {
  GLShader::SubroutineMap subroutines;

  for (auto prop : _vboProps) {
    if (props.find(prop) != props.end() &&
        activeShader->hasVertexAttribute(prop->getName())) {
      const ScaleRefShPtr& scalePtr = prop->getScaleReference();
      if (scalePtr != nullptr) {
        scalePtr->bindUniformsToRenderer(
            activeShader, subroutines, "_" + prop->getName());
      }
    }
  }

  for (auto prop : _ssboProps) {
    if (props.find(prop) != props.end()) {
      const ScaleRefShPtr& scalePtr = prop->getScaleReference();
      if (scalePtr != nullptr &&
          activeShader->hasShaderStorageBlockAttribute(prop->getDataColumnName())) {
        scalePtr->bindUniformsToRenderer(
            activeShader, subroutines, "_" + prop->getName());
      }
    }
  }

  for (auto prop : _uniformProps) {
    if (props.find(prop) != props.end() &&
        activeShader->hasUniformAttribute(prop->getName())) {
      const ScaleRefShPtr& scalePtr = prop->getScaleReference();
      if (scalePtr != nullptr) {
        scalePtr->bindUniformsToRenderer(
            activeShader, subroutines, "_" + prop->getName());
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

  BaseMark::_bindIDPropUniformAttributes(activeShader);
  BaseMark::_bindUniformProperties(activeShader);
  if (isFillPass) {
    BaseMark::_setColorConvertSubroutines(activeShader, _fillColor, subroutines);
  } else {
    BaseMark::_setColorConvertSubroutines(activeShader, _strokeColor, subroutines);
  }

  if (subroutines.size()) {
    activeShader->setSubroutines(subroutines);
  }

  activeShader->setUniformAttribute("uViewProjMatrix",
                                    _ctx->getViewProjMatrix().getDataArrayRef());
}

void PolyMark::_updateRenderPropertyGpuResources(const QueryRendererContext* ctx,
                                                 const std::set<GpuId>& usedGpus,
                                                 const std::set<GpuId>& unusedGpus) {
  std::set<BaseRenderProperty*> props(_usedFillProps);
  props.insert(_usedStrokeProps.begin(), _usedStrokeProps.end());
  for (auto prop : props) {
    prop->initGpuResources(ctx, usedGpus, unusedGpus);
  }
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
  QueryPolyDataTableShPtr polyTable;
  SqlQueryPolyDataTableShPtr sqlTable =
      std::dynamic_pointer_cast<SqlQueryPolyDataTableJSON>(_dataPtr);
  if (sqlTable) {
    // it's an SQLQUERY poly data table, but is it cached or not
    QueryPolyDataTableShPtr polyCacheTable = sqlTable->getPolyCacheTable();
    if (polyCacheTable) {
      // cached, use cache inside table
      polyTable = polyCacheTable;
    } else {
      // uncached, use table directly
      polyTable = sqlTable;
    }
  } else {
    // some other poly data table?
    polyTable = std::dynamic_pointer_cast<BaseQueryPolyDataTable>(_dataPtr);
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
      ShaderUtils::bindViewportToShader(
          renderer, itr->second.shaderPtr, ShaderUtils::ViewportBindMode::HeightWidth);
    }

    // NOTE: the ibo will be bound with the vao object
    renderer->bindVertexArray(itr->second.vaoPtr);
    _bindUniformProperties(itr->second.shaderPtr.get(), _usedFillPropsConst, true);

    auto indvbo_polys = polyTable->getGLIndirectDrawVertexBuffer_polys(gpuId).lock();
    auto indvbo_bounds = polyTable->getGLIndirectDrawVertexBuffer_bounds(gpuId).lock();
    CHECK(indvbo_polys && indvbo_bounds);

    const RowsAndPolysPerRenderGroup& rowsAndPolysPerRenderGroup =
        polyTable->getRowsAndPolysPerRenderGroup(gpuId);

    if (_ssboProps.size()) {
      // the same ssbo should be used for all ssbo props, so only need to grab
      // from first one
      ssbo = (*_ssboProps.begin())->getSsboPtr(gpuId)->getGLShaderStorageBufferPtr();
      CHECK(ssbo);
      CHECK(ssbo->numItems() == indvbo_bounds->numItems());

      renderer->bindShaderStorageBuffer(ssbo);
      itr->second.shaderPtr->bindShaderStorageBufferToBlock(getFillBlockName(), ssbo);
    }

    const auto numPolys = indvbo_bounds->numItems();
    itr->second.shaderPtr->setUniformAttribute("totalNumPolys",
                                               static_cast<int>(numPolys));

    START_RENDERER_TIMER(polys_timer);

    // start stencil-then-cover
    _configureRendererForStencilThenCoverStage(renderer, kStencilThenCoverStage_Start);

    // do we have any render groups?
    if (rowsAndPolysPerRenderGroup.size()) {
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
        _configureRendererForStencilThenCoverStage(renderer,
                                                   kStencilThenCoverStage_Stencil);

        // draw poly fans of this group
        renderer->bindIndirectDrawBuffer(indvbo_polys);
        renderer->drawIndirectVertexBuffers(GL_TRIANGLE_FAN, polyFanStart, numPolyFans);
        polyFanStart += numPolyFans;

        // cover mode
        _configureRendererForStencilThenCoverStage(renderer,
                                                   kStencilThenCoverStage_Cover);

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
      _configureRendererForStencilThenCoverStage(renderer,
                                                 kStencilThenCoverStage_Stencil);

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
    ShaderUtils::bindViewportToShader(
        renderer, itr->second.strokeShaderPtr, ShaderUtils::ViewportBindMode::All);

    // NOTE: the ibo will be bound with the vao object
    renderer->bindVertexArray(itr->second.strokeVaoPtr);
    _bindUniformProperties(
        itr->second.strokeShaderPtr.get(), _usedStrokePropsConst, false);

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
      itr->second.strokeShaderPtr->bindShaderStorageBufferToBlock(getStrokeBlockName(),
                                                                  ssbo);
      itr->second.strokeShaderPtr->setUniformAttribute("uSSBOIndexBase", (int)0);
    }

    auto numItems = indvbo_lines->numItems();
    itr->second.strokeShaderPtr->setUniformAttribute<int>("totalNumItems",
                                                          static_cast<int>(numItems));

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

void PolyMark::_configureRendererForStencilThenCoverStage(
    ::Rendering::GL::GLRenderer* renderer,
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
