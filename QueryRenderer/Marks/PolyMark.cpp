#include "PolyMark.h"
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/Resources/ResourceManager.h>
#include <GfxDriver/ShaderCompiler/ShaderManager.h>
#include <Shared/scope.h>
#include <regex>
#include "../Data/QueryPolyDataTable.h"
#include "../Projections/Projection.h"
#include "../Utils/ProfUtils.h"
#include "../Utils/ShaderUtils.h"
#include "MarkProjectionShaderPolicy.h"
#include "Utils.h"

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::ShaderStage;
using ::GfxDriver::VboLayoutAttrToShaderAttrMap;
using ::GfxDriver::GL::GLIndexBufferShPtr;
using ::GfxDriver::GL::GLShader;
using ::GfxDriver::GL::GLShaderBlockLayout;
using ::GfxDriver::GL::OpenGLContext;
using ShaderBuilder = ::GfxDriver::ShaderManager::Builder;

namespace {
inline std::string getFillBlockName() {
  return "PolyData";
}

inline std::string getStrokeBlockName() {
  return "LineData";
}
}  // namespace

PolyMark::PolyMark(const JSONLocation& obj_loc, QueryRendererContext& ctx)
    : BaseMark(GeomType::POLYS, ctx, obj_loc, QueryDataTableBaseType::POLY, true)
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

  _usedFillPropsConst.insert(_usedFillProps.begin(), _usedFillProps.end());
  _usedStrokePropsConst.insert(_usedStrokeProps.begin(), _usedStrokeProps.end());
  _initPropertiesFromJSONObj(obj_loc, true, true);
  _initTransformsFromJSONObj(obj_loc, getCoordProps());
  _initGpuResources(_ctx, true);
  _jsonPath = obj_loc.getPathRef();
  _updateShader();
}

PolyMark::~PolyMark() {}

BaseRenderPropertyConstSet PolyMark::_getUsedProps() const {
  BaseRenderPropertyConstSet rtn(_usedFillPropsConst);
  rtn.insert(_usedStrokePropsConst.begin(), _usedStrokePropsConst.end());
  return rtn;
}

void PolyMark::_initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                          const bool dataChanged,
                                          const bool init) {
  const auto prop_loc = obj_loc.getMember(JSONSchema_v1::Marks::kPropertiesProp);
  RUNTIME_EX_ASSERT(
      prop_loc.isValid(),
      RapidJSONUtils::createJsonParseError(
          obj_loc,
          "Poly mark objects must have a \"" +
              std::string(JSONSchema_v1::Marks::kPropertiesProp) + "\" property."));

  auto prevPath = _propertiesJsonPath;
  _propertiesJsonPath = obj_loc.getPathRef();
  if (!_ctx.isJSONCacheUpToDate(prevPath, prop_loc) || dataChanged || init) {
    RUNTIME_EX_ASSERT(prop_loc.isObject(),
                      RapidJSONUtils::createJsonParseError(
                          prop_loc, "Property must be a json object."));

    const auto objNumCheck = BaseMark::validateNumPropFunc(*this);
    const auto objColorCheck = BaseMark::validateColorPropFunc(*this);
    const auto objEnumCheck = BaseMark::validateEnumPropFunc(*this);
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
              "\"" + _x.getName() + "\" mark property must exist for poly marks."));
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
              "\"" + _y.getName() + "\" mark property must exist for poly marks."));
        });

    const bool prevIsFillEnabled = _doFill();
    const bool prevIsStrokeEnabled = _doStroke();

    initPropFunc(prop_loc,
                 &_opacity,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const JSONLocation&) { _opacity.initializeValue(1.0f); });

    const auto prevFillColorType = _fillColor.getColorType();
    initPropFunc(
        prop_loc,
        &_fillColor,
        objColorCheck,
        nullptr,
        nullptr,
        nullptr,
        [this](const JSONLocation&) {
          _fillColor.initializeValue(::GfxDriver::ColorUnion(0.0f, 0.0f, 0.0f, 1.0f));
        });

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
    // NOTE: as of 02/22/2018, accumulation rendering has not been activated
    // for polys, but leaving the following check preemptively.
    // TODO(scb): Boilerplate to move into scale builder validation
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

    const auto isFillEnabled = _doFill();
    if (isFillEnabled != prevIsFillEnabled ||
        (isFillEnabled && _fillColor.getColorType() != prevFillColorType)) {
      setShaderDirty();
    }

    initPropFunc(prop_loc,
                 &_strokeWidth,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const JSONLocation&) { _strokeWidth.initializeValue(0); });

    initPropFunc(prop_loc,
                 &_lineJoin,
                 objEnumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const JSONLocation&) {
                   _lineJoin.initializeValue(static_cast<int>(LineJoinType::MITER));
                 });

    initPropFunc(prop_loc,
                 &_miterLimit,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const JSONLocation&) {
                   // set default miterLimit to 10.0
                   _miterLimit.initializeValue(10.0);
                 });

    const auto prevStrokeColorType = _strokeColor.getColorType();
    initPropFunc(
        prop_loc,
        &_strokeColor,
        objColorCheck,
        nullptr,
        nullptr,
        nullptr,
        [this](const JSONLocation&) {
          _strokeColor.initializeValue(::GfxDriver::ColorUnion(1.0f, 1.0f, 1.0f, 1.0f));
        });

    initPropFunc(prop_loc,
                 &_strokeOpacity,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const JSONLocation&) { _strokeOpacity.initializeValue(1.0f); });

    const auto isStrokeEnabled = _doStroke();
    if (isStrokeEnabled != prevIsStrokeEnabled ||
        (isStrokeEnabled && _strokeColor.getColorType() != prevStrokeColorType)) {
      setShaderDirty();
    }

    _initIds(dataChanged);

    if (init || dataChanged) {
      _updateProps(_getUsedProps());
    }
  }
}

void PolyMark::_buildShaders(ShaderBuilderVector& builders,
                             const BaseRenderPropertyConstSet& props,
                             const std::string& ssboName,
                             const std::string& ssboInstanceName) {
  // TODO(croot): support per vertex colors?
  bool usePerVertColor = false;
  for (auto& builder : builders) {
    builder->replaceFirstTag("usePerVertColor", std::to_string(usePerVertColor));
  }

  // TODO(scb): support per vertex opacity?
  bool usePerVertOpacity = false;
  for (auto& builder : builders) {
    builder->replaceFirstTag("usePerVertOpacity", std::to_string(usePerVertOpacity));
  }

  // TODO(scb): support per vertex fill opacity?
  bool usePerVertFillOpacity = false;
  for (auto& builder : builders) {
    builder->replaceFirstTag("usePerVertFillOpacity",
                             std::to_string(usePerVertFillOpacity));
  }

  // TODO(croot): support per vertex widths?
  bool usePerVertWidth = false;
  for (auto& builder : builders) {
    builder->replaceFirstTag("usePerVertWidth", std::to_string(usePerVertWidth));
  }

  // TODO(scb): support per vertex stroke opacity?
  bool usePerVertStrokeOpacity = false;
  for (auto& builder : builders) {
    builder->replaceFirstTag("usePerVertStrokeOpacity",
                             std::to_string(usePerVertStrokeOpacity));
  }

  bool usePerVertId = false;
  for (auto& builder : builders) {
    builder->replaceFirstTag("usePerVertId", std::to_string(usePerVertId));
  }

  // Inject remaining code (prop types, scales, projections, casting, etc.)
  BaseMark::_insertPropertyCodeInShaderBuilders(builders,
                                                props,
                                                MarkProjectionShaderPolicy({&_x, &_y}),
                                                &ssboName,
                                                &ssboInstanceName);
}

void PolyMark::_dataRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr) {
  if (!_shaderDirty && _perGpuData.size() &&
      (refEventType == RefEventType::UPDATE || refEventType == RefEventType::REPLACE)) {
    auto dataPtr = std::dynamic_pointer_cast<SqlQueryPolyDataTableJSON>(refObjPtr);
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
      auto& markGpuData = _perGpuData.begin()->second;
      if (!markGpuData.fillShaders.empty()) {
        checkForDirtyShader(markGpuData.fillShaders[0].get(), getFillBlockName());
      }
      if (!_shaderDirty && !markGpuData.strokeShaders.empty()) {
        checkForDirtyShader(markGpuData.strokeShaders[0].get(), getStrokeBlockName());
      }

      if (dataPtr->hasQueryTypeChanged()) {
        setPropsDirty();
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
  if (!_shaderDirty || !_perGpuData.size() || _isEmpty || !_ctx.isReadyForRender(*this)) {
    // early out
    return;
  }

  ShaderBuilderVector poly_builders, line_builders;

  bool do_fill = _doFill();
  auto& shader_mgr = _ctx.getShaderManager();
  if (do_fill) {
    poly_builders = shader_mgr.createBuilderVector(
        {{"Marks/polyTemplate.vert", ShaderBuilder::Requires::kTypeDefinesGLSL},
         {"Marks/polyTemplate.frag"}});

    _buildShaders(poly_builders, _usedFillPropsConst, getFillBlockName(), "polyData");

    _buildSubroutineBindings(*poly_builders[0], _usedFillPropsConst);
    _buildSubroutineBindings(*poly_builders[1], _usedFillPropsConst);
    BaseMark::_setColorConvertSubroutines(*poly_builders[0], _fillColor);
  }

  bool do_stroke = _doStroke();
  if (do_stroke) {
    line_builders = shader_mgr.createBuilderVector(
        {{"Marks/lineTemplate.vert", ShaderBuilder::Requires::kTypeDefinesGLSL},
         {"Marks/lineTemplate.frag"},
         {"Marks/lineTemplate.geom"}});

    _buildShaders(line_builders, _usedStrokePropsConst, getStrokeBlockName(), "lineData");
    line_builders[2]->replaceFirstTag("doStrokeAccum", std::to_string(false));

    _buildSubroutineBindings(*line_builders[0], _usedStrokePropsConst);
    _buildSubroutineBindings(*line_builders[1], _usedStrokePropsConst);
    BaseMark::_setColorConvertSubroutines(*line_builders[0], _strokeColor);
  }

  _ctx.clearMarkShaders(*this);
  if (do_fill) {
    _ctx.buildMarkShaders(
        *this, MarkGpuResourceSlot::kFill, "PolyMark Fill", poly_builders);
  }
  if (do_stroke) {
    _ctx.buildMarkShaders(
        *this, MarkGpuResourceSlot::kStroke, "PolyMark Stroke", line_builders);
  }

  _shaderDirty = false;

  // set the props dirty to force a rebind with the new shader
  setPropsDirty();
}

void PolyMark::_buildSubroutineBindings(ShaderBuilder& builder,
                                        const BaseRenderPropertyConstSet& props) {
  for (auto prop : _propBufLocState.vboProps) {
    if (props.find(prop) != props.end()) {
      const auto& scale_ref_ptr = prop->getScaleReference();
      if (scale_ref_ptr != nullptr) {
        scale_ref_ptr->buildSubroutineBindings(builder, "_" + prop->getName());
      }
    }
  }

  for (auto prop : _propBufLocState.ssboProps) {
    if (props.find(prop) != props.end()) {
      const auto& scale_ref_ptr = prop->getScaleReference();
      if (scale_ref_ptr != nullptr) {
        scale_ref_ptr->buildSubroutineBindings(builder, "_" + prop->getName());
      }
    }
  }

  for (auto prop : _propBufLocState.uniformProps) {
    if (props.find(prop) != props.end()) {
      const auto& scale_ref_ptr = prop->getScaleReference();
      if (scale_ref_ptr != nullptr) {
        scale_ref_ptr->buildSubroutineBindings(builder, "_" + prop->getName());
      }
    }
  }
}

void PolyMark::_buildAttrMap(const GpuId& gpuId,
                             const BaseRenderPropertyConstSet& vboProps,
                             ::GfxDriver::GL::GLShader* activeShader,
                             ::GfxDriver::VboLayoutAttrToShaderAttrMap& attrMap) {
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

void PolyMark::_buildFillPrimitiveAssemblies(PerGpuData& gpuData) {
  CHECK(!gpuData.fillShaders.empty());
  VboLayoutAttrToShaderAttrMap attrMap;
  _buildAttrMap(gpuData.getGpuId(),
                _propBufLocState.vboProps,
                gpuData.fillShaders[0].get(),
                attrMap);
  gpuData.fillPrimitiveAssemblies.clear();
  gpuData.fillPrimitiveAssemblies.push_back(
      gpuData.getDeviceContext().createPrimitiveAssembly());
  gpuData.fillPrimitiveAssemblies.back()->initialize("PolyMark (Fill)", attrMap, nullptr);
}

void PolyMark::_buildStrokePrimitiveAssemblies(PerGpuData& gpuData) {
  CHECK(!gpuData.strokeShaders.empty());
  VboLayoutAttrToShaderAttrMap attrMap;
  _buildAttrMap(gpuData.getGpuId(),
                _propBufLocState.vboProps,
                gpuData.strokeShaders[0].get(),
                attrMap);
  gpuData.strokePrimitiveAssemblies.clear();
  gpuData.strokePrimitiveAssemblies.push_back(
      gpuData.getDeviceContext().createPrimitiveAssembly());
  gpuData.strokePrimitiveAssemblies.back()->initialize(
      "PolyMark (Stroke)", attrMap, nullptr);
}

void PolyMark::_bindUniformProperties(::GfxDriver::GL::GLShader* activeShader,
                                      const BaseRenderPropertyConstSet& props,
                                      const bool isFillPass) {
  for (auto prop : _propBufLocState.vboProps) {
    if (props.find(prop) != props.end() &&
        activeShader->hasVertexAttribute(prop->getName())) {
      const auto& scaleRefPtr = prop->getScaleReference();
      if (scaleRefPtr != nullptr) {
        scaleRefPtr->bindUniforms(*activeShader, "_" + prop->getName());
      }
    }
  }

  for (auto prop : _propBufLocState.ssboProps) {
    if (props.find(prop) != props.end()) {
      const auto& scaleRefPtr = prop->getScaleReference();
      if (scaleRefPtr != nullptr &&
          activeShader->hasShaderStorageBlockAttribute(prop->getDataColumnName())) {
        scaleRefPtr->bindUniforms(*activeShader, "_" + prop->getName());
      }
    }
  }

  for (auto prop : _propBufLocState.uniformProps) {
    if (props.find(prop) != props.end()) {
      const auto& scaleRefPtr = prop->getScaleReference();
      if (scaleRefPtr != nullptr) {
        scaleRefPtr->bindUniforms(*activeShader, "_" + prop->getName());
      }

      if (activeShader->hasUniformAttribute(prop->getName())) {
        prop->bindUniformToRenderer(activeShader, prop->getName());
      }
    }
  }

  for (auto prop : _propBufLocState.decimalProps) {
    if (props.find(prop) != props.end()) {
      prop->bindUniformScaleToRenderer(activeShader);
    }
  }

  BaseMark::_bindIDPropUniformAttributes(activeShader);
  BaseMark::_bindUniformProperties(activeShader);

  activeShader->setUniformAttribute("uViewProjMatrix",
                                    _ctx.getViewProjMatrix().getDataArrayRef());
}

void PolyMark::_updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                                 const std::set<GpuId>& usedGpus,
                                                 const std::set<GpuId>& unusedGpus) {
  BaseRenderPropertySet props(_usedFillProps);
  props.insert(_usedStrokeProps.begin(), _usedStrokeProps.end());
  for (auto prop : props) {
    prop->initGpuResources(ctx, usedGpus, unusedGpus);
  }
}

bool PolyMark::draw(const GfxDriver::DeviceContext& deviceContext,
                    const PerGpuData& markGpuData) {
  // NOTE: shader should have been updated before calling this
  START_RENDERER_TIMER(draw_timer);

  auto glContext = OpenGLContext::getGLFromDevice(deviceContext);

  CHECK(_dataPtr);
  QueryPolyDataTableShPtr polyTable;
  auto sqlTable = std::dynamic_pointer_cast<SqlQueryPolyDataTableJSON>(_dataPtr);
  if (sqlTable) {
    // it's an SQLQUERY poly data table, but is it cached or not
    auto polyCacheTable = sqlTable->getPolyCacheTable();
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

  GfxDriver::GL::GLShaderStorageBufferShPtr ssbo;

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

  if (!markGpuData.fillShaders.empty()) {
    CHECK(!markGpuData.fillPrimitiveAssemblies.empty());

    // now bind the shader
    glContext->bindShader(markGpuData.fillShaders[0]);

    if (hasProjection()) {
      ShaderUtils::bindViewportToShader(glContext,
                                        markGpuData.fillShaders[0],
                                        ShaderUtils::ViewportBindMode::HeightWidth);
    }

    // NOTE: the ibo will be bound with the vao object
    markGpuData.fillPrimitiveAssemblies[0]->bindGLVertexArray();
    _bindUniformProperties(markGpuData.fillShaders[0].get(), _usedFillPropsConst, true);

    if (!_ctx.getShaderManager().isSpirvEnabled()) {
      markGpuData.fillShaders[0]->bindSubroutines();
    }

    auto const gpuId = deviceContext.getGpuId();
    auto indvbo_polys = polyTable->getGLIndirectDrawVertexBuffer_polys(gpuId).lock();
    auto indvbo_bounds = polyTable->getGLIndirectDrawVertexBuffer_bounds(gpuId).lock();
    CHECK(indvbo_polys && indvbo_bounds);

    auto const& rowsAndPolysPerRenderGroup =
        polyTable->getRowsAndPolysPerRenderGroup(gpuId);

    if (_propBufLocState.ssboProps.size()) {
      // the same ssbo should be used for all ssbo props, so only need to grab
      // from first one
      ssbo = (*_propBufLocState.ssboProps.begin())
                 ->getSsboPtr(gpuId)
                 ->getGLShaderStorageBufferPtr();
      CHECK(ssbo);
      CHECK(ssbo->numItems() == indvbo_bounds->numItems());

      glContext->bindShaderStorageBuffer(ssbo);
      markGpuData.fillShaders[0]->bindShaderStorageBufferToBlock(getFillBlockName(),
                                                                 ssbo);
    }

    auto const numPolys = indvbo_bounds->numItems();
    markGpuData.fillShaders[0]->setUniformAttribute("totalNumPolys",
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
      for (auto const& rp : rowsAndPolysPerRenderGroup) {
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
        if (_propBufLocState.ssboProps.size()) {
          markGpuData.fillShaders[0]->setUniformAttribute("uSSBOIndexBase", boundsStart);
        }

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
      if (_propBufLocState.ssboProps.size()) {
        markGpuData.fillShaders[0]->setUniformAttribute("uSSBOIndexBase", (int)0);
      }

      // draw bounds quads of this group
      glContext->bindIndirectDrawBuffer(indvbo_bounds);
      glContext->drawIndirectVertexBuffers(GL_TRIANGLE_FAN);
    }

    // end stencil-then-cover
    _configureRendererForStencilThenCoverStage(glContext, kStencilThenCoverStage_Finish);

    STOP_RENDERER_TIMER(polys_timer, glContext, INFO, "draw(polys)");
  }

  // now draw outlines

  if (!markGpuData.strokeShaders.empty()) {
    // reset the ubo to null and re-grab if there are stroke-related props in it
    ssbo = nullptr;

    CHECK(!markGpuData.strokePrimitiveAssemblies.empty());

    // now bind the shader
    glContext->bindShader(markGpuData.strokeShaders[0]);

    // set the viewport in the shader, the viewport is needed
    // to do screen-space line widths
    ShaderUtils::bindViewportToShader(
        glContext, markGpuData.strokeShaders[0], ShaderUtils::ViewportBindMode::All);

    // NOTE: the ibo will be bound with the vao object
    markGpuData.strokePrimitiveAssemblies[0]->bindGLVertexArray();
    _bindUniformProperties(
        markGpuData.strokeShaders[0].get(), _usedStrokePropsConst, false);

    if (!_ctx.getShaderManager().isSpirvEnabled()) {
      markGpuData.strokeShaders[0]->bindSubroutines();
    }

    auto const gpuId = deviceContext.getGpuId();
    auto indvbo_lines = polyTable->getGLIndirectDrawVertexBuffer_lines(gpuId).lock();
    CHECK(indvbo_lines);
    glContext->bindIndirectDrawBuffer(indvbo_lines);

    if (_propBufLocState.ssboProps.size()) {
      // the same SSBO should be used for all SSBO props, so only need to grab
      // from first one
      ssbo = (*_propBufLocState.ssboProps.begin())
                 ->getSsboPtr(gpuId)
                 ->getGLShaderStorageBufferPtr();
      CHECK(ssbo);
      CHECK(ssbo->numItems() == indvbo_lines->numItems());

      glContext->bindShaderStorageBuffer(ssbo);
      markGpuData.strokeShaders[0]->bindShaderStorageBufferToBlock(getStrokeBlockName(),
                                                                   ssbo);
      markGpuData.strokeShaders[0]->setUniformAttribute("uSSBOIndexBase", (int)0);
    }

    auto const numItems = indvbo_lines->numItems();
    markGpuData.strokeShaders[0]->setUniformAttribute<int>("totalNumItems",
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
  return "PolyMark " + std::string(_ctx.getRenderSession());
}

void PolyMark::_configureRendererForStencilThenCoverStage(
    ::GfxDriver::GL::OpenGLContext* glContext,
    StencilThenCoverStage eStencilThenCoverStage) {
  switch (eStencilThenCoverStage) {
    case kStencilThenCoverStage_Start: {
      glContext->enable(GL_STENCIL_TEST);
      glContext->clearStencilAttachment(0);
      break;
    }
    case kStencilThenCoverStage_Stencil: {
      glContext->disable(GL_DEPTH_TEST);
      glContext->setStencilFunc(GL_ALWAYS, 1, 1);
      glContext->setStencilOp(GL_INVERT, GL_INVERT, GL_INVERT);
      glContext->setColorMask(false, false, false, false);
      break;
    }
    case kStencilThenCoverStage_Cover: {
      glContext->enable(GL_DEPTH_TEST);
      glContext->setStencilFunc(GL_EQUAL, 1, 1);
      glContext->setStencilOp(GL_ZERO, GL_ZERO, GL_ZERO);
      glContext->setColorMask(true, true, true, true);
      break;
    }
    case kStencilThenCoverStage_Finish: {
      glContext->disable(GL_STENCIL_TEST);
      break;
    }
  }
}

}  // namespace QueryRenderer
