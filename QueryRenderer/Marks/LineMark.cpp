#include "LineMark.h"
#include <Rendering/Renderer/GL/GLRenderer.h>
#include <Rendering/Renderer/GL/GLResourceManager.h>
#include <Rendering/ShaderCompiler/Library.h>
#include "../Data/QueryLineDataTable.h"
#include "../Projections/Projection.h"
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
inline std::string getLineBlockName() {
  return "LineData";
}
}  // namespace

struct LineMarkProjectionPolicy {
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
constexpr char LineMarkProjectionPolicy::DeclFuncNameStr[];

LineMark::LineMark(const Value& obj,
                   const rapidjson::Pointer& objPath,
                   const QueryRendererContextShPtr& ctx)
    : BaseMark(GeomType::LINES, ctx, obj, objPath, QueryDataTableBaseType::LINE, true)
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
  _usedProps = {&_x,
                &_y,
                &_opacity,
                &_strokeColor,
                &_strokeWidth,
                &_strokeOpacity,
                &_lineJoin,
                &_miterLimit};

  // TODO(scb): move to id management to BaseMark
  if (_ctx->doHitTest()) {
    _usedProps.insert(&_id);
  }
  _usedPropsConst.insert(_usedProps.begin(), _usedProps.end());
  _initPropertiesFromJSONObj(obj, objPath, true, true);
  _initGpuResources(_ctx.get(), true);
  _jsonPath = objPath;
  _updateShader();
}

LineMark::~LineMark() {}

BaseRenderPropertyConstSet LineMark::_getUsedProps() const {
  return _usedPropsConst;
}

void LineMark::_initPropertiesFromJSONObj(const Value& obj,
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
          "line mark objects must have a \"" + propertiesProp + "\" property."));

  const Value& propObj = mitr->value;

  auto prevPath = _propertiesJsonPath;
  _propertiesJsonPath = objPath.Append(propertiesProp.c_str(), propertiesProp.length());
  if (!_ctx->isJSONCacheUpToDate(prevPath, propObj) || dataChanged || init) {
    RUNTIME_EX_ASSERT(
        propObj.IsObject(),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(),
            propObj,
            "The \"" + propertiesProp + "\" property of marks must be a json object."));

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
              "\"" + _x.getName() + "\" mark property must exist for line marks."));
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
              "\"" + _y.getName() + "\" mark property must exist for line marks."));
        });

    initPropFunc(propObj,
                 &_opacity,
                 _opacityJsonPath,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) { _opacity.initializeValue(1.0f); });

    initPropFunc(propObj,
                 &_strokeWidth,
                 _strokeWidthJsonPath,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) { _strokeWidth.initializeValue(0); });

    initPropFunc(propObj,
                 &_strokeOpacity,
                 _strokeOpacityJsonPath,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) { _strokeOpacity.initializeValue(1.0f); });

    // validate the opacities with accumulation rendering
    // opacity/strokeOpacity must be a uniform set to 1.0 if accumulation
    // is activated on the strokeColor
    // TODO(croot): use opacity as a weight when accumulating
    // NOTE: as of 02/22/2018, accumulation rendering has not been activated
    // for lines, but leaving the following check preemptively.
    const auto& strokeColorScale = _strokeColor.getScaleReference();
    RUNTIME_EX_ASSERT(
        !strokeColorScale ||
            strokeColorScale->getAccumulatorType() == AccumulatorType::UNDEFINED ||
            (!_opacity.isDataDriven() && _opacity.getUniformValue() >= 1.0f &&
             !_strokeOpacity.isDataDriven() && _strokeOpacity.getUniformValue() >= 1.0f),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(),
            propObj,
            "Color property \"" + _strokeColor.getName() +
                "\" is referencing an accumulator scale. The \"" + _opacity.getName() +
                "\" and \"" + _strokeOpacity.getName() +
                "\" properties need to be explicitly set to 1 (without a scale "
                "reference) or removed "
                "from the vega. Opacities < 1 are currently unsupported with "
                "accumulation rendering."));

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

    BaseMark::initIdPropertyFromJSONObj(*this, _id, _idJsonPath, dataChanged, propObj);

    if (init || dataChanged) {
      _updateProps(_getUsedProps());
    }
  }
}

void LineMark::_buildShaderSrc(std::vector<std::string>& shaderSrcs,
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
        "Line mark references projection but no projection object was found.");
    projectionPtr->updateShader(shaderSrcs[0], LineMarkProjectionPolicy());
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
    CHECK(_dataPtr && _dataPtr->getBaseType() == QueryDataTableBaseType::LINE);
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
  BaseMark::_insertFeatureCodeInShaderSrcs(shaderSrcs, _usedPropsConst);

  // TODO(croot): Make thread safe?
}

void LineMark::_dataRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr) {
  if (!_shaderDirty && _perGpuData.size() &&
      (refEventType == RefEventType::UPDATE || refEventType == RefEventType::REPLACE)) {
    auto dataPtr = std::dynamic_pointer_cast<BaseQueryDataTableSQLJSON>(refObjPtr);
    if (dataPtr) {
      auto ssboLayout = dataPtr->getSsboQueryDataLayout();

      // NOTE: all shader ptrs should be the same on all gpus, so we only need to grab the
      // shaders from the first one.
      auto itr = _perGpuData.begin();
      if (itr->second.strokeShaderPtr) {
        if (itr->second.strokeShaderPtr->hasShaderStorageBlock(getLineBlockName())) {
          if (!ssboLayout) {
            setShaderDirty();
          } else {
            auto shaderBlock = itr->second.strokeShaderPtr->getShaderStorageBlockLayout(
                getLineBlockName());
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
      }
    }
  }
}

bool LineMark::_doStroke() {
  return (_strokeWidth.isDataDriven() || _strokeWidth.getUniformValue() > 0) &&
         (_strokeColor.isDataDriven() || _strokeColor.getUniformValue().opacity() > 0) &&
         (_strokeOpacity.isDataDriven() || _strokeOpacity.getUniformValue() > 0) &&
         (_opacity.isDataDriven() || _opacity.getUniformValue() > 0);
}

void LineMark::_updateShader() {
  if (!_shaderDirty || !_perGpuData.size() || _isEmpty || !_ctx->isReadyForRender()) {
    // early out
    return;
  }

  std::vector<std::string> lineShaders;

  bool doStroke = _doStroke();
  if (doStroke) {
    lineShaders = {_ctx->getShaderLibrary()->get("Marks/lineTemplate.vert"),
                   _ctx->getShaderLibrary()->get("Marks/lineTemplate.frag"),
                   _ctx->getShaderLibrary()->get("Marks/lineTemplate.geom")};
    _buildShaderSrc(lineShaders, _usedPropsConst, getLineBlockName(), "lineData");
  }

  // TODO(croot): Make thread safe?
  GLRenderer* prevRenderer = GLRenderer::getCurrentThreadRenderer();
  GLRenderer* currRenderer = nullptr;
  RootPerGpuDataShPtr qrmGpuData;
  for (auto& itr : _perGpuData) {
    qrmGpuData = itr.second.getRootPerGpuData();
    qrmGpuData->makeActiveOnCurrentThread();
    currRenderer = dynamic_cast<GLRenderer*>(qrmGpuData->rendererPtr.get());

    GLResourceManagerShPtr rsrcMgr = currRenderer->getResourceManager();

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

void LineMark::_buildVAOData(
    const GpuId& gpuId,
    const BaseMark::PropMap& vboProps,
    const QueryDataTableShPtr& dataPtr,
    ::Rendering::GL::Resources::GLShader* activeShader,
    ::Rendering::GL::Resources::VboLayoutAttrToShaderAttrMap& attrMap,
    ::Rendering::GL::Resources::GLIndexBufferShPtr& ibo) {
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
                        "Invalid line mark. The sizes of the vertex buffer attributes do "
                        "not match for gpuId " +
                            std::to_string(gpuId) + ". " + std::to_string(vboSize) +
                            "!=" + std::to_string(itrSize));
    }

    itr->addToVboAttrMap(gpuId, attrMap);
  }

  CHECK(dataPtr);
  QueryLineDataTableShPtr lineTable =
      std::dynamic_pointer_cast<BaseQueryLineDataTable>(dataPtr);
  CHECK(lineTable);
  ibo = lineTable->getGLIndexBuffer(gpuId).lock();
}

void LineMark::_buildStrokeVAO(const GpuId& gpuId,
                               ::Rendering::GL::GLRenderer* renderer,
                               ::Rendering::GL::GLResourceManagerShPtr& rsrcMgr,
                               PerGpuData& gpuData) {
  VboLayoutAttrToShaderAttrMap attrMap;
  GLIndexBufferShPtr ibo;
  _buildVAOData(gpuId, _vboProps, _dataPtr, gpuData.strokeShaderPtr.get(), attrMap, ibo);
  gpuData.strokeVaoPtr = rsrcMgr->createVertexArray(attrMap, ibo);
}

void LineMark::_bindUniformProperties(::Rendering::GL::Resources::GLShader* activeShader,
                                      const BaseRenderPropertyConstSet& props,
                                      const bool isFillPass) {
  GLShader::SubroutineMap subroutines;

  for (const auto prop : _vboProps) {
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

      prop->bindUniformToRenderer(activeShader, prop->getName());
    }
  }

  for (auto prop : _decimalProps) {
    if (props.find(prop) != props.end()) {
      prop->bindUniformScaleToRenderer(activeShader);
    }
  }

  BaseMark::_bindIDPropUniformAttributes(activeShader);
  BaseMark::_bindUniformProperties(activeShader);
  BaseMark::_setColorConvertSubroutines(activeShader, _strokeColor, subroutines);

  if (subroutines.size()) {
    activeShader->setSubroutines(subroutines);
  }

  activeShader->setUniformAttribute("uViewProjMatrix",
                                    _ctx->getViewProjMatrix().getDataArrayRef());
}

void LineMark::_updateRenderPropertyGpuResources(const QueryRendererContext* ctx,
                                                 const std::set<GpuId>& usedGpus,
                                                 const std::set<GpuId>& unusedGpus) {
  for (auto prop : _usedProps) {
    prop->initGpuResources(ctx, usedGpus, unusedGpus);
  }
}

bool LineMark::draw(::Rendering::GL::GLRenderer* renderer, const GpuId& gpuId) {
  // NOTE: shader should have been updated before calling this
  auto itr = _perGpuData.find(gpuId);
  if (itr == _perGpuData.end() || _isEmpty) {
    return false;
  }

  RootPerGpuDataShPtr qrmGpuData = itr->second.getRootPerGpuData();
  CHECK(qrmGpuData);

  ::Rendering::Renderer* rndr = qrmGpuData->rendererPtr.get();
  CHECK(rndr == renderer);

  CHECK(_dataPtr);
  QueryLineDataTableShPtr lineTable =
      std::dynamic_pointer_cast<BaseQueryLineDataTable>(_dataPtr);
  CHECK(lineTable);

  ::Rendering::GL::Resources::GLShaderStorageBufferShPtr ssbo;

  // draw lines
  if (itr->second.strokeShaderPtr) {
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
    _bindUniformProperties(itr->second.strokeShaderPtr.get(), _usedPropsConst, false);

    if (_ssboProps.size()) {
      // the same ssbo should be used for all ssbo props, so only need to grab
      // from first one
      ssbo = (*_ssboProps.begin())->getSsboPtr(gpuId)->getGLShaderStorageBufferPtr();

      renderer->bindShaderStorageBuffer(ssbo);
      itr->second.strokeShaderPtr->setUniformAttribute("uSSBOIndexBase", (int)0);
    }

    auto indvbo = lineTable->getGLIndirectDrawVertexBuffer(gpuId).lock();

    CHECK(indvbo);
    renderer->bindIndirectDrawBuffer(indvbo);

    auto indibo = lineTable->getGLIndirectDrawIndexBuffer(gpuId).lock();

    if (indibo) {
      renderer->bindIndirectDrawBuffer(indibo);
      if (ssbo) {
        itr->second.strokeShaderPtr->bindShaderStorageBufferToBlock(getLineBlockName(),
                                                                    ssbo);
      }
      renderer->drawIndirectIndexBuffers(GL_LINE_STRIP_ADJACENCY);
    } else {
      if (ssbo) {
        itr->second.strokeShaderPtr->bindShaderStorageBufferToBlock(getLineBlockName(),
                                                                    ssbo);
      }
      renderer->drawIndirectVertexBuffers(GL_LINE_STRIP_ADJACENCY);
    }
  }

  return true;
}

LineMark::operator std::string() const {
  return "LineMark " + to_string(_ctx->getUserWidgetIds());
}

};  // namespace QueryRenderer
