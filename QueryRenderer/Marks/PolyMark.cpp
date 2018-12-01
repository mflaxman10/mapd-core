#include "PolyMark.h"
#include <GfxDriver/Drivers/GL/GLResourceManager.h>
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/ShaderCompiler/Builder.h>
#include <Shared/scope.h>
#include <regex>
#include "../Data/QueryPolyDataTable.h"
#include "../Projections/Projection.h"
#include "../Utils/ProfUtils.h"
#include "../Utils/ShaderUtils.h"
#include "MarkProjectionShaderPolicy.h"

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::GL::GLIndexBufferShPtr;
using ::GfxDriver::GL::GLResourceManagerShPtr;
using ::GfxDriver::GL::GLShaderBlockLayout;
using ::GfxDriver::GL::OpenGLContext;
using ::GfxDriver::GL::VboLayoutAttrToShaderAttrMap;
using rapidjson::Value;

namespace {
inline std::string getFillBlockName() {
  return "PolyData";
}

inline std::string getStrokeBlockName() {
  return "LineData";
}
}  // namespace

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
          _ctx->getRenderSession(),
          obj,
          "poly mark objects must have a \"" + propertiesProp + "\" property."));

  const Value& propObj = mitr->value;

  auto prevPath = _propertiesJsonPath;
  _propertiesJsonPath = objPath.Append(propertiesProp.c_str(), propertiesProp.length());
  if (!_ctx->isJSONCacheUpToDate(prevPath, propObj) || dataChanged || init) {
    RUNTIME_EX_ASSERT(propObj.IsObject(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getRenderSession(),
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
              _ctx->getRenderSession(),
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
              _ctx->getRenderSession(),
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
                       ::GfxDriver::Colors::ColorUnion(0.0f, 0.0f, 0.0f, 1.0f));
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
            _ctx->getRenderSession(),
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
                       ::GfxDriver::Colors::ColorUnion(1.0f, 1.0f, 1.0f, 1.0f));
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

  bool usePerVertId = false;
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(shaderSrc, "<usePerVertId>", std::to_string(usePerVertId));
  }
  // Inject remaining code (prop types, scales, projections, casting, etc.)
  BaseMark::_insertPropertyCodeInShaderSrcs(shaderSrcs,
                                            props,
                                            MarkProjectionShaderPolicy({&_x, &_y}),
                                            &ssboName,
                                            &ssboInstanceName);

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
  auto builder = _ctx->getShaderBuilder();
  if (doFill) {
    polyShaders = {builder->getTemplate("Marks/polyTemplate.vert"),
                   builder->getTemplate("Marks/polyTemplate.frag")};

    _buildShaderSrc(polyShaders, _usedFillPropsConst, getFillBlockName(), "polyData");
  }

  bool doStroke = _doStroke();
  if (doStroke) {
    lineShaders = {builder->getTemplate("Marks/lineTemplate.vert"),
                   builder->getTemplate("Marks/lineTemplate.frag"),
                   builder->getTemplate("Marks/lineTemplate.geom")};

    _buildShaderSrc(lineShaders, _usedStrokePropsConst, getStrokeBlockName(), "lineData");

    boost::replace_first(lineShaders[2], "<doStrokeAccum>", std::to_string(false));
  }

  RootPerGpuDataShPtr qrmGpuData;
  ::GfxDriver::DeviceContext::ContextGuard ctx_guard(nullptr, true);
  for (auto& itr : _perGpuData) {
    qrmGpuData = itr.second.getRootPerGpuData();
    auto glContext = dynamic_cast<OpenGLContext*>(qrmGpuData->deviceContextPtr.get());
    ctx_guard.activate(glContext);

    GLResourceManagerShPtr rsrcMgr = glContext->getResourceManager();

    if (doFill) {
      itr.second.shaderPtr =
          rsrcMgr->createShader(builder->addExtensionAndPreprocessorInfo(polyShaders[0]),
                                builder->addExtensionAndPreprocessorInfo(polyShaders[1]));
    } else {
      itr.second.shaderPtr.reset();
    }

    if (doStroke) {
      itr.second.strokeShaderPtr =
          rsrcMgr->createShader(builder->addExtensionAndPreprocessorInfo(lineShaders[0]),
                                builder->addExtensionAndPreprocessorInfo(lineShaders[1]),
                                builder->addExtensionAndPreprocessorInfo(lineShaders[2]));
    } else {
      itr.second.strokeShaderPtr.reset();
    }

    // TODO(croot): should check the shader block layout attached
    // to the uniform buffer with that in the shader when the GLShader
    // is fixed to parse the shader code to add uniform interface block
    // attrs in the order they're defined in the shader because there
    // doesn't seem to be an opengl api to get those in order.
  }

  _shaderDirty = false;

  // set the props dirty to force a rebind with the new shader
  setPropsDirty();
}

void PolyMark::_buildAttrMap(const GpuId& gpuId,
                             const BaseMark::PropMap& vboProps,
                             ::GfxDriver::GL::GLShader* activeShader,
                             ::GfxDriver::GL::VboLayoutAttrToShaderAttrMap& attrMap) {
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
                             ::GfxDriver::GL::OpenGLContext* glContext,
                             ::GfxDriver::GL::GLResourceManagerShPtr& rsrcMgr,
                             PerGpuData& gpuData) {
  VboLayoutAttrToShaderAttrMap attrMap;
  _buildAttrMap(gpuId, _vboProps, gpuData.shaderPtr.get(), attrMap);
  gpuData.vaoPtr = rsrcMgr->createVertexArray(attrMap, nullptr);
}

void PolyMark::_buildStrokeVAO(const GpuId& gpuId,
                               ::GfxDriver::GL::OpenGLContext* glContext,
                               ::GfxDriver::GL::GLResourceManagerShPtr& rsrcMgr,
                               PerGpuData& gpuData) {
  VboLayoutAttrToShaderAttrMap attrMap;
  _buildAttrMap(gpuId, _vboProps, gpuData.strokeShaderPtr.get(), attrMap);
  gpuData.strokeVaoPtr = rsrcMgr->createVertexArray(attrMap, nullptr);
}

void PolyMark::_bindUniformProperties(::GfxDriver::GL::GLShader* activeShader,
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
    if (props.find(prop) != props.end()) {
      const auto& scalePtr = prop->getScaleReference();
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

bool PolyMark::draw(::GfxDriver::GL::OpenGLContext* glContext, const GpuId& gpuId) {
  // NOTE: shader should have been updated before calling this
  auto itr = _perGpuData.find(gpuId);
  if (itr == _perGpuData.end() || _isEmpty) {
    return false;
  }

  START_RENDERER_TIMER(draw_timer);

  RootPerGpuDataShPtr qrmGpuData = itr->second.getRootPerGpuData();
  CHECK(qrmGpuData);

  ::GfxDriver::DeviceContext* dvc = qrmGpuData->deviceContextPtr.get();
  CHECK(dvc == glContext);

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

  ::GfxDriver::GL::GLShaderStorageBufferShPtr ssbo;

  const auto currEnableDepth = glContext->getAttr<bool>(GL_DEPTH_TEST);
  const auto currClearDepth = glContext->getAttr<float>(GL_DEPTH_CLEAR_VALUE);
  const auto currDepthFunc = glContext->getAttr<GLenum>(GL_DEPTH_FUNC);

  ScopeGuard const depthtestScopeGuard = [=] {
    glContext->setEnabled(GL_DEPTH_TEST, currEnableDepth);
    glContext->setDepthFunc(currDepthFunc);
    glContext->setClearDepth(currClearDepth);
  };

  glContext->setClearDepth(0.0f);
  glContext->setDepthFunc(GL_GEQUAL);
  glContext->clearDepth();

  if (itr->second.shaderPtr) {
    CHECK(itr->second.vaoPtr);

    // now bind the shader
    glContext->bindShader(itr->second.shaderPtr);

    if (hasProjection()) {
      ShaderUtils::bindViewportToShader(
          glContext, itr->second.shaderPtr, ShaderUtils::ViewportBindMode::HeightWidth);
    }

    // NOTE: the ibo will be bound with the vao object
    glContext->bindVertexArray(itr->second.vaoPtr);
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

      glContext->bindShaderStorageBuffer(ssbo);
      itr->second.shaderPtr->bindShaderStorageBufferToBlock(getFillBlockName(), ssbo);
    }

    const auto numPolys = indvbo_bounds->numItems();
    itr->second.shaderPtr->setUniformAttribute("totalNumPolys",
                                               static_cast<int>(numPolys));

    START_RENDERER_TIMER(polys_timer);

    // start stencil-then-cover
    _configureRendererForStencilThenCoverStage(glContext, kStencilThenCoverStage_Start);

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
        _configureRendererForStencilThenCoverStage(glContext,
                                                   kStencilThenCoverStage_Stencil);

        // draw poly fans of this group
        glContext->bindIndirectDrawBuffer(indvbo_polys);
        glContext->drawIndirectVertexBuffers(GL_TRIANGLE_FAN, polyFanStart, numPolyFans);
        polyFanStart += numPolyFans;

        // cover mode
        _configureRendererForStencilThenCoverStage(glContext,
                                                   kStencilThenCoverStage_Cover);

        // set SSBO index base
        itr->second.shaderPtr->setUniformAttribute("uSSBOIndexBase", boundsStart);

        // draw bounds quads of this group
        glContext->bindIndirectDrawBuffer(indvbo_bounds);
        glContext->drawIndirectVertexBuffers(GL_TRIANGLE_FAN, boundsStart, numBounds);
        boundsStart += numBounds;
      }
    } else {
      //
      // no render groups defined
      // just render all the polys and bounds in one pass
      // this may result in overlap artefacts
      //

      // stencil mode
      _configureRendererForStencilThenCoverStage(glContext,
                                                 kStencilThenCoverStage_Stencil);

      // draw poly fans of this group
      glContext->bindIndirectDrawBuffer(indvbo_polys);
      glContext->drawIndirectVertexBuffers(GL_TRIANGLE_FAN);

      // cover mode
      _configureRendererForStencilThenCoverStage(glContext, kStencilThenCoverStage_Cover);

      // set SSBO index base
      itr->second.shaderPtr->setUniformAttribute("uSSBOIndexBase", (int)0);

      // draw bounds quads of this group
      glContext->bindIndirectDrawBuffer(indvbo_bounds);
      glContext->drawIndirectVertexBuffers(GL_TRIANGLE_FAN);
    }

    // end stencil-then-cover
    _configureRendererForStencilThenCoverStage(glContext, kStencilThenCoverStage_Finish);

    STOP_RENDERER_TIMER(polys_timer, glContext, INFO, "draw(polys)");
  }

  // now draw outlines

  if (itr->second.strokeShaderPtr) {
    // reset the ubo to null and re-grab if there are stroke-related props in it
    ssbo = nullptr;

    CHECK(itr->second.strokeVaoPtr);

    // now bind the shader
    glContext->bindShader(itr->second.strokeShaderPtr);

    // set the viewport in the shader, the viewport is needed
    // to do screen-space line widths
    ShaderUtils::bindViewportToShader(
        glContext, itr->second.strokeShaderPtr, ShaderUtils::ViewportBindMode::All);

    // NOTE: the ibo will be bound with the vao object
    glContext->bindVertexArray(itr->second.strokeVaoPtr);
    _bindUniformProperties(
        itr->second.strokeShaderPtr.get(), _usedStrokePropsConst, false);

    auto indvbo_lines = polyTable->getGLIndirectDrawVertexBuffer_lines(gpuId).lock();
    CHECK(indvbo_lines);
    glContext->bindIndirectDrawBuffer(indvbo_lines);

    if (_ssboProps.size()) {
      // the same SSBO should be used for all SSBO props, so only need to grab
      // from first one
      ssbo = (*_ssboProps.begin())->getSsboPtr(gpuId)->getGLShaderStorageBufferPtr();
      CHECK(ssbo);
      CHECK(ssbo->numItems() == indvbo_lines->numItems());

      glContext->bindShaderStorageBuffer(ssbo);
      itr->second.strokeShaderPtr->bindShaderStorageBufferToBlock(getStrokeBlockName(),
                                                                  ssbo);
      itr->second.strokeShaderPtr->setUniformAttribute("uSSBOIndexBase", (int)0);
    }

    auto numItems = indvbo_lines->numItems();
    itr->second.strokeShaderPtr->setUniformAttribute<int>("totalNumItems",
                                                          static_cast<int>(numItems));

    START_RENDERER_TIMER(lines_timer);

    glContext->enable(GL_DEPTH_TEST);

    glContext->drawIndirectVertexBuffers(GL_LINE_STRIP_ADJACENCY);

    STOP_RENDERER_TIMER(lines_timer, glContext, INFO, "draw(lines)");
  }

  STOP_RENDERER_TIMER(draw_timer, glContext, INFO, "draw");

  return true;
}

PolyMark::operator std::string() const {
  return "PolyMark " + std::string(_ctx->getRenderSession());
}

void PolyMark::_configureRendererForStencilThenCoverStage(
    ::GfxDriver::GL::OpenGLContext* glContext,
    StencilThenCoverStage eStencilThenCoverStage) {
  switch (eStencilThenCoverStage) {
    case kStencilThenCoverStage_Start: {
      glContext->enable(GL_STENCIL_TEST);
      glContext->clearStencilAttachment(0);
    } break;
    case kStencilThenCoverStage_Stencil: {
      glContext->disable(GL_DEPTH_TEST);
      glContext->setStencilFunc(GL_ALWAYS, 1, 1);
      glContext->setStencilOp(GL_INVERT, GL_INVERT, GL_INVERT);
      glContext->setColorMask(false, false, false, false);
    } break;
    case kStencilThenCoverStage_Cover: {
      glContext->enable(GL_DEPTH_TEST);
      glContext->setStencilFunc(GL_EQUAL, 1, 1);
      glContext->setStencilOp(GL_ZERO, GL_ZERO, GL_ZERO);
      glContext->setColorMask(true, true, true, true);
    } break;
    case kStencilThenCoverStage_Finish: {
      glContext->disable(GL_STENCIL_TEST);
    } break;
  }
}

}  // namespace QueryRenderer
