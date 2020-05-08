#include "QueryRenderer/Marks/PolyMark.h"

#include <regex>

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Data/QueryPolyDataTable.h"
#include "QueryRenderer/Marks/MarkProjectionShaderPolicy.h"
#include "QueryRenderer/Marks/Utils.h"
#include "QueryRenderer/Projections/Projection.h"
#include "QueryRenderer/Utils/ProfUtils.h"
#include "Shared/scope.h"

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::ShaderBlockLayout;
using ::GfxDriver::ShaderStage;
using ::GfxDriver::VboLayoutAttrToShaderAttrMap;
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
      if (dataPtr->hasLayoutChanged(QDTLayoutChangedFlags::kSsboContents)) {
        setShaderDirty();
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
        {{"Marks/polyTemplate.vert"}, {"Marks/polyTemplate.frag"}});

    _buildShaders(poly_builders, _usedFillPropsConst, getFillBlockName(), "polyData");

    _buildSubroutineBindings(*poly_builders[0], _usedFillPropsConst);
    _buildSubroutineBindings(*poly_builders[1], _usedFillPropsConst);
    BaseMark::_setColorConvertSubroutines(*poly_builders[0], _fillColor);
  }

  bool do_stroke = _doStroke();
  if (do_stroke) {
    line_builders = shader_mgr.createBuilderVector({{"Marks/lineTemplate.vert"},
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
                             GfxDriver::Material& activeMaterial,
                             GfxDriver::VboLayoutAttrToShaderAttrMap& attrMap) {
  int cnt = 0;
  int vboSize = 0;
  int itrSize = 0;
  for (auto& itr : vboProps) {
    if (!activeMaterial.hasVertexAttribute(itr->getName())) {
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
  CHECK(!gpuData.fillMaterials.empty());
  VboLayoutAttrToShaderAttrMap attrMap;
  _buildAttrMap(
      gpuData.getGpuId(), _propBufLocState.vboProps, *gpuData.fillMaterials[0], attrMap);
  gpuData.fillPrimitiveAssemblies.clear();
  gpuData.fillPrimitiveAssemblies.push_back(
      gpuData.getResourceManager().createPrimitiveAssembly(
          "PolyMark (Fill)", *gpuData.fillMaterials[0], attrMap, nullptr));
}

void PolyMark::_buildStrokePrimitiveAssemblies(PerGpuData& gpuData) {
  CHECK(!gpuData.strokeMaterials.empty());
  VboLayoutAttrToShaderAttrMap attrMap;
  _buildAttrMap(gpuData.getGpuId(),
                _propBufLocState.vboProps,
                *gpuData.strokeMaterials[0],
                attrMap);
  gpuData.strokePrimitiveAssemblies.clear();
  gpuData.strokePrimitiveAssemblies.push_back(
      gpuData.getResourceManager().createPrimitiveAssembly(
          "PolyMark (Stroke)", *gpuData.strokeMaterials[0], attrMap, nullptr));
}

void PolyMark::_bindUniformProperties(GfxDriver::Material& activeMaterial,
                                      const BaseRenderPropertyConstSet& props,
                                      const bool isFillPass) {
  for (auto prop : _propBufLocState.vboProps) {
    if (props.find(prop) != props.end() &&
        activeMaterial.hasVertexAttribute(prop->getName())) {
      const auto& scaleRefPtr = prop->getScaleReference();
      if (scaleRefPtr != nullptr) {
        scaleRefPtr->bindUniforms(activeMaterial, "_" + prop->getName());
      }
    }
  }

  for (auto prop : _propBufLocState.ssboProps) {
    if (props.find(prop) != props.end()) {
      const auto& scaleRefPtr = prop->getScaleReference();
      if (scaleRefPtr != nullptr) {
        scaleRefPtr->bindUniforms(activeMaterial, "_" + prop->getName());
      }
    }
  }

  for (auto prop : _propBufLocState.uniformProps) {
    if (props.find(prop) != props.end()) {
      const auto& scaleRefPtr = prop->getScaleReference();
      if (scaleRefPtr != nullptr) {
        scaleRefPtr->bindUniforms(activeMaterial, "_" + prop->getName());
      }

      prop->bindUniformToRenderer(activeMaterial, prop->getName());
    }
  }

  for (auto prop : _propBufLocState.decimalProps) {
    if (props.find(prop) != props.end()) {
      prop->bindUniformScaleToRenderer(activeMaterial);
    }
  }

  BaseMark::_bindIDPropUniformAttributes(activeMaterial);
  BaseMark::_bindUniformProperties(activeMaterial);

  activeMaterial.setUniformAttribute("uViewProjMatrix",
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

  auto gl_context = OpenGLContext::getGLFromDevice(deviceContext);

  ///////////////////////////////////////////////////////////////////////////////
  //
  // PIPELINE INIT

  auto pipeline_descriptor = gl_context->getResourceManager().createPipelineDescriptor();

  // mark-type-agnostic fixed pipeline state normally set by QueryRenderer::renderPasses()

  pipeline_descriptor->setEnableBlend(true);
  pipeline_descriptor->setBlendEquation(gfx::BlendEquation::kAdd);
  pipeline_descriptor->setBlendFunc(gfx::BlendFunc::kOne,
                                    gfx::BlendFunc::kOneMinusSrcAlpha);
  pipeline_descriptor->setEnableDepthTest(false);

  // dynamic pipeline actions/state normally set by QueryRenderer::renderPasses()

  pipeline_descriptor->setEnableMultisample(!hasAccumulator());

  // mark-type-specific actions/state

  // per-pass, below

  // END OF PIPELINE INIT
  //
  ///////////////////////////////////////////////////////////////////////////////

  ScopeGuard const unbind = [&] {
    pipeline_descriptor->setToDefault();
    gl_context->activatePipelineDescriptor(*pipeline_descriptor);
  };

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

  const GfxDriver::ShaderStorageBuffer* ssbo = nullptr;

  pipeline_descriptor->setDepthFunc(gfx::DepthFunc::kGreaterOrEqual);
  gl_context->clearDepthAttachmentToZero();

  if (!markGpuData.fillMaterials.empty()) {
    CHECK(!markGpuData.fillPrimitiveAssemblies.empty());

    ScopeGuard const restore_pass_state = [&] {
      if (ssbo) {
        markGpuData.fillMaterials[0]->bindShaderStorageBufferToBlock(getFillBlockName(),
                                                                     nullptr);
      }
    };

    if (hasProjection()) {
      markGpuData.fillMaterials[0]->setViewportAttributes(
          0, 0, _ctx.getWidth(), _ctx.getHeight());
    }

    _bindUniformProperties(*markGpuData.fillMaterials[0], _usedFillPropsConst, true);

    auto const gpuId = deviceContext.getGpuId();
    auto indvbo_polys = polyTable->getIndirectDrawVertexBuffer_polys(gpuId);
    auto indvbo_bounds = polyTable->getIndirectDrawVertexBuffer_bounds(gpuId);
    CHECK(indvbo_polys && indvbo_bounds);

    auto const& rowsAndPolysPerRenderGroup =
        polyTable->getRowsAndPolysPerRenderGroup(gpuId);

    if (_propBufLocState.ssboProps.size()) {
      // the same ssbo should be used for all ssbo props, so only need to grab
      // from first one
      ssbo = (*_propBufLocState.ssboProps.begin())
                 ->getSsboPtr(gpuId)
                 ->getShaderStorageBufferPtr();
      CHECK(ssbo);
      CHECK(ssbo->getLayoutManager().numItems() == indvbo_bounds->numItems());

      markGpuData.fillMaterials[0]->bindShaderStorageBufferToBlock(getFillBlockName(),
                                                                   ssbo);
    }

    auto const numPolys = indvbo_bounds->numItems();
    markGpuData.fillMaterials[0]->setUniformAttribute("totalNumPolys",
                                                      static_cast<uint32_t>(numPolys));

    START_RENDERER_TIMER(polys_timer);

    // start stencil-then-cover
    configureForStencilThenCoverStage(pipeline_descriptor, kStencilThenCoverStage_Start);
    gl_context->activatePipelineDescriptor(*pipeline_descriptor);

    gl_context->clearStencilAttachmentToZero();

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
        configureForStencilThenCoverStage(pipeline_descriptor,
                                          kStencilThenCoverStage_Stencil);

        pipeline_descriptor->setPrimitiveAssembly(
            markGpuData.fillPrimitiveAssemblies[0].get());
        pipeline_descriptor->setIndirectDrawVertexBuffer(indvbo_polys);
        pipeline_descriptor->setMaterial(markGpuData.fillMaterials[0].get());

        gl_context->activatePipelineDescriptor(*pipeline_descriptor);

        // draw poly fans of this group
        gl_context->drawIndirectVertexBuffers(GL_TRIANGLE_FAN, polyFanStart, numPolyFans);
        polyFanStart += numPolyFans;

        // cover mode
        configureForStencilThenCoverStage(pipeline_descriptor,
                                          kStencilThenCoverStage_Cover);

        pipeline_descriptor->setPrimitiveAssembly(
            markGpuData.fillPrimitiveAssemblies[0].get());
        pipeline_descriptor->setIndirectDrawVertexBuffer(indvbo_bounds);
        pipeline_descriptor->setMaterial(markGpuData.fillMaterials[0].get());

        gl_context->activatePipelineDescriptor(*pipeline_descriptor);

        // set SSBO index base
        if (_propBufLocState.ssboProps.size()) {
          markGpuData.fillMaterials[0]->setUniformAttribute(
              "uSSBOIndexBase", static_cast<int32_t>(boundsStart));
        }

        // draw bounds quads of this group
        gl_context->drawIndirectVertexBuffers(GL_TRIANGLE_FAN, boundsStart, numBounds);
        boundsStart += numBounds;
      }
    } else {
      //
      // no render groups defined
      // just render all the polys and bounds in one pass
      // this may result in overlap artefacts
      //

      // stencil mode
      configureForStencilThenCoverStage(pipeline_descriptor,
                                        kStencilThenCoverStage_Stencil);

      pipeline_descriptor->setPrimitiveAssembly(
          markGpuData.fillPrimitiveAssemblies[0].get());
      pipeline_descriptor->setIndirectDrawVertexBuffer(indvbo_polys);
      pipeline_descriptor->setMaterial(markGpuData.fillMaterials[0].get());

      gl_context->activatePipelineDescriptor(*pipeline_descriptor);

      // draw poly fans of this group
      gl_context->drawIndirectVertexBuffers(GL_TRIANGLE_FAN);

      // cover mode
      configureForStencilThenCoverStage(pipeline_descriptor,
                                        kStencilThenCoverStage_Cover);

      pipeline_descriptor->setPrimitiveAssembly(
          markGpuData.fillPrimitiveAssemblies[0].get());
      pipeline_descriptor->setIndirectDrawVertexBuffer(indvbo_bounds);
      pipeline_descriptor->setMaterial(markGpuData.fillMaterials[0].get());

      gl_context->activatePipelineDescriptor(*pipeline_descriptor);

      // set SSBO index base
      if (_propBufLocState.ssboProps.size()) {
        markGpuData.fillMaterials[0]->setUniformAttribute("uSSBOIndexBase",
                                                          static_cast<int32_t>(0));
      }

      // draw bounds quads of this group
      gl_context->drawIndirectVertexBuffers(GL_TRIANGLE_FAN);
    }

    // end stencil-then-cover
    configureForStencilThenCoverStage(pipeline_descriptor, kStencilThenCoverStage_Finish);
    gl_context->activatePipelineDescriptor(*pipeline_descriptor);

    STOP_RENDERER_TIMER(polys_timer, gl_context, INFO, "draw(polys)");
  }

  // now draw outlines

  if (!markGpuData.strokeMaterials.empty()) {
    // reset the ubo to null and re-grab if there are stroke-related props in it
    ssbo = nullptr;

    CHECK(!markGpuData.strokePrimitiveAssemblies.empty());

    ScopeGuard const restore_pass_state = [&] {
      if (ssbo) {
        markGpuData.strokeMaterials[0]->bindShaderStorageBufferToBlock(
            getStrokeBlockName(), nullptr);
      }
    };

    // set the viewport in the shader, the viewport is needed
    // to do screen-space line widths
    markGpuData.strokeMaterials[0]->setViewportAttributes(
        0, 0, _ctx.getWidth(), _ctx.getHeight());

    _bindUniformProperties(*markGpuData.strokeMaterials[0], _usedStrokePropsConst, false);

    auto const gpuId = deviceContext.getGpuId();
    auto indvbo_lines = polyTable->getIndirectDrawVertexBuffer_lines(gpuId);
    CHECK(indvbo_lines);

    if (_propBufLocState.ssboProps.size()) {
      // the same SSBO should be used for all SSBO props, so only need to grab
      // from first one
      ssbo = (*_propBufLocState.ssboProps.begin())
                 ->getSsboPtr(gpuId)
                 ->getShaderStorageBufferPtr();
      CHECK(ssbo);
      CHECK(ssbo->getLayoutManager().numItems() == indvbo_lines->numItems());

      markGpuData.strokeMaterials[0]->bindShaderStorageBufferToBlock(getStrokeBlockName(),
                                                                     ssbo);
      markGpuData.strokeMaterials[0]->setUniformAttribute("uSSBOIndexBase",
                                                          static_cast<int32_t>(0));
    }

    auto const numItems = indvbo_lines->numItems();
    markGpuData.strokeMaterials[0]->setUniformAttribute<int>("totalNumItems",
                                                             static_cast<int>(numItems));

    START_RENDERER_TIMER(lines_timer);

    pipeline_descriptor->setEnableDepthTest(true);

    pipeline_descriptor->setPrimitiveAssembly(
        markGpuData.strokePrimitiveAssemblies[0].get());
    pipeline_descriptor->setIndirectDrawVertexBuffer(indvbo_lines);
    pipeline_descriptor->setMaterial(markGpuData.strokeMaterials[0].get());

    gl_context->activatePipelineDescriptor(*pipeline_descriptor);

    gl_context->drawIndirectVertexBuffers(GL_LINE_STRIP_ADJACENCY);

    STOP_RENDERER_TIMER(lines_timer, gl_context, INFO, "draw(lines)");
  }

  STOP_RENDERER_TIMER(draw_timer, gl_context, INFO, "draw");

  return true;
}

PolyMark::operator std::string() const {
  return "PolyMark " + std::string(_ctx.getRenderSession());
}

void PolyMark::configureForStencilThenCoverStage(
    gfx::PipelineDescriptorUqPtr& pipeline_descriptor,
    StencilThenCoverStage eStencilThenCoverStage) {
  switch (eStencilThenCoverStage) {
    case kStencilThenCoverStage_Start: {
      pipeline_descriptor->setEnableStencilTest(true);
      break;
    }
    case kStencilThenCoverStage_Stencil: {
      pipeline_descriptor->setEnableDepthTest(false);
      pipeline_descriptor->setStencilFunc(gfx::StencilFunc::kAlways, 1, 1);
      pipeline_descriptor->setStencilOp(
          gfx::StencilOp::kInvert, gfx::StencilOp::kInvert, gfx::StencilOp::kInvert);
      pipeline_descriptor->setColorMask(false);
      break;
    }
    case kStencilThenCoverStage_Cover: {
      pipeline_descriptor->setEnableDepthTest(true);
      pipeline_descriptor->setStencilFunc(gfx::StencilFunc::kEqual, 1, 1);
      pipeline_descriptor->setStencilOp(
          gfx::StencilOp::kZero, gfx::StencilOp::kZero, gfx::StencilOp::kZero);
      pipeline_descriptor->setColorMask(true);
      break;
    }
    case kStencilThenCoverStage_Finish: {
      pipeline_descriptor->setEnableStencilTest(false);
      break;
    }
  }
}

}  // namespace QueryRenderer
