#include "QueryRenderer/Marks/PolyMark.h"

#include <regex>

#include "GfxDriver/Commands/CommandList.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Data/QueryPolyDataTable.h"
#include "QueryRenderer/Marks/MarkProjectionShaderPolicy.h"
#include "QueryRenderer/Marks/Utils.h"
#include "QueryRenderer/Projections/Projection.h"
#include "QueryRenderer/Utils/ProfUtils.h"
#include "Shared/scope.h"

namespace QueryRenderer {

using ::GfxDriver::ShaderBlockLayout;
using ::GfxDriver::ShaderStage;
using ::GfxDriver::VboLayoutAttrToShaderAttrMap;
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
    const auto initPropFunc = [this, dataChanged](const auto& prop_loc,
                                                  auto* prop,
                                                  auto validateTypeFunc,
                                                  auto postUpdateFunc,
                                                  auto postDataUpdateFunc,
                                                  auto postUpToDateFunc,
                                                  auto postEmptyFunc) {
      return BaseMark::initPropFromJSONObj(&_ctx,
                                           _dataPtr,
                                           dataChanged,
                                           prop_loc,
                                           prop,
                                           _propertiesJsonPath,
                                           validateTypeFunc,
                                           postUpdateFunc,
                                           postDataUpdateFunc,
                                           postUpToDateFunc,
                                           postEmptyFunc);
    };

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
  auto* ssbo_name_p = ssboName.size() ? &ssboName : nullptr;
  auto* ssbo_instance_name_p = ssboInstanceName.size() ? &ssboInstanceName : nullptr;
  BaseMark::_insertPropertyCodeInShaderBuilders(builders,
                                                props,
                                                MarkProjectionShaderPolicy({&_x, &_y}),
                                                ssbo_name_p,
                                                ssbo_instance_name_p);
}

void PolyMark::_dataRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr) {
  if (!_shaderDirty && _perGpuData.size() &&
      (refEventType == RefEventType::kUpdate || refEventType == RefEventType::kReplace)) {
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
  RENDER_LOG_SCOPE();
  if (!_shaderDirty || !_perGpuData.size() || _isEmpty || !_ctx.isReadyForRender(*this)) {
    // early out
    RENDER_LOG() << "nothing to do";
    return;
  }
  RENDER_LOG() << "building shaders";

  ShaderBuilderVector poly_stencil_builders, poly_cover_builders, line_builders;

  bool do_fill = _doFill();
  auto& shader_mgr = _ctx.getShaderManager();
  if (do_fill) {
    poly_stencil_builders =
        shader_mgr.createBuilderVector({{"Marks/polyTemplate_stencil.vert"}});

    poly_cover_builders = shader_mgr.createBuilderVector(
        {{"Marks/polyTemplate_cover.vert"}, {"Marks/polyTemplate_cover.frag"}});

    _buildShaders(
        poly_stencil_builders, _usedFillPropsConst, getFillBlockName(), "polyData");
    _buildShaders(
        poly_cover_builders, _usedFillPropsConst, getFillBlockName(), "polyData");

    // only cover shaders have these
    _buildSubroutineBindings(*poly_cover_builders[0], _usedFillPropsConst);
    _buildSubroutineBindings(*poly_cover_builders[1], _usedFillPropsConst);
    BaseMark::_setColorConvertSubroutines(*poly_cover_builders[0], _fillColor);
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
    _ctx.buildMarkShaders(*this,
                          MarkGpuResourceSlot::kFill,
                          "PolyMark Stencil",
                          std::move(poly_stencil_builders));
    _ctx.buildMarkShaders(*this,
                          MarkGpuResourceSlot::kFill,
                          "PolyMark Fill",
                          std::move(poly_cover_builders));
  }
  if (do_stroke) {
    _ctx.buildMarkShaders(
        *this, MarkGpuResourceSlot::kStroke, "PolyMark Stroke", std::move(line_builders));
  }

  _shaderDirty = false;

  // set the props dirty to force a rebind with the new shader
  setPropsDirty();
}

void PolyMark::_buildPipelineDescriptors() {
  if (!pipeline_descriptors_[kStencil]) {
    CHECK(!pipeline_descriptors_[kCover]);
    CHECK(!pipeline_descriptors_[kOutline]);
    pipeline_descriptors_[kStencil] = std::make_unique<gfx::PipelineDescriptor>();
    pipeline_descriptors_[kCover] = std::make_unique<gfx::PipelineDescriptor>();
    pipeline_descriptors_[kOutline] = std::make_unique<gfx::PipelineDescriptor>();
    CHECK(pipeline_descriptors_[kStencil]);
    CHECK(pipeline_descriptors_[kCover]);
    CHECK(pipeline_descriptors_[kOutline]);
  }

  //
  // stencil
  //

  pipeline_descriptors_[kStencil]->setEnableMultisample(!hasAccumulator());
  pipeline_descriptors_[kStencil]->setDepthFunc(gfx::DepthFunc::kGreaterOrEqual);
  pipeline_descriptors_[kStencil]->setEnableStencilTest(true);
  pipeline_descriptors_[kStencil]->setEnableDepthTest(false);
  pipeline_descriptors_[kStencil]->setStencilFunc(gfx::StencilFunc::kAlways, 1, 1);
  pipeline_descriptors_[kStencil]->setStencilOp(
      gfx::StencilOp::kInvert, gfx::StencilOp::kInvert, gfx::StencilOp::kInvert);
  pipeline_descriptors_[kStencil]->setColorMask(false);

  //
  // cover
  //

  pipeline_descriptors_[kCover]->setEnableMultisample(!hasAccumulator());
  pipeline_descriptors_[kCover]->setDepthFunc(gfx::DepthFunc::kGreaterOrEqual);
  pipeline_descriptors_[kCover]->setEnableStencilTest(true);
  pipeline_descriptors_[kCover]->setEnableDepthTest(true);
  pipeline_descriptors_[kCover]->setStencilFunc(gfx::StencilFunc::kEqual, 1, 1);
  pipeline_descriptors_[kCover]->setStencilOp(
      gfx::StencilOp::kZero, gfx::StencilOp::kZero, gfx::StencilOp::kZero);
  pipeline_descriptors_[kCover]->setColorMask(true);

  //
  // outline
  //

  pipeline_descriptors_[kOutline]->setEnableMultisample(!hasAccumulator());
  pipeline_descriptors_[kOutline]->setEnableDepthTest(true);
  pipeline_descriptors_[kOutline]->setDepthFunc(gfx::DepthFunc::kGreaterOrEqual);
}

void PolyMark::_buildPipelines(PerGpuData& perGpuData) {
  perGpuData.destroyPipelines();
  perGpuData.pipelines.resize(3);

  CHECK(_dataPtr);
  auto polyTable = std::dynamic_pointer_cast<BaseQueryPolyDataTable>(_dataPtr);
  CHECK(polyTable);

  if (perGpuData.fillPrimitiveAssemblies.size() &&
      perGpuData.fillPrimitiveAssemblies[0]) {
    CHECK(perGpuData.fillMaterials.size() && perGpuData.fillMaterials[0]);

    auto indvbo_polys =
        polyTable->getIndirectDrawVertexBuffer_polys(perGpuData.getGpuId());
    auto indvbo_bounds =
        polyTable->getIndirectDrawVertexBuffer_bounds(perGpuData.getGpuId());
    CHECK(indvbo_polys && indvbo_bounds);

    //
    // stencil
    //

    perGpuData.pipelines[kStencil] = perGpuData.getResourceManager().createPipeline(
        "PolyMark Stencil",
        pipeline_descriptors_[kStencil].get(),
        perGpuData.fillMaterials[kStencil].get(),
        perGpuData.fillPrimitiveAssemblies[kStencil].get(),
        indvbo_polys);

    //
    // cover
    //

    perGpuData.pipelines[kCover] = perGpuData.getResourceManager().createPipeline(
        "PolyMark Cover",
        pipeline_descriptors_[kCover].get(),
        perGpuData.fillMaterials[kCover].get(),
        perGpuData.fillPrimitiveAssemblies[kCover].get(),
        indvbo_bounds);
  }

  if (perGpuData.strokePrimitiveAssemblies.size() &&
      perGpuData.strokePrimitiveAssemblies[0]) {
    CHECK(perGpuData.strokeMaterials.size() && perGpuData.strokeMaterials[0]);

    auto indvbo_lines =
        polyTable->getIndirectDrawVertexBuffer_lines(perGpuData.getGpuId());
    CHECK(indvbo_lines);

    //
    // outline
    //

    perGpuData.pipelines[kOutline] = perGpuData.getResourceManager().createPipeline(
        "PolyMark Outline",
        pipeline_descriptors_[kOutline].get(),
        perGpuData.strokeMaterials[0].get(),
        perGpuData.strokePrimitiveAssemblies[0].get(),
        indvbo_lines);
  }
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
  gpuData.fillPrimitiveAssemblies.clear();
  VboLayoutAttrToShaderAttrMap attr_map_stencil, attr_map_cover;
  _buildAttrMap(gpuData.getGpuId(),
                _propBufLocState.vboProps,
                *gpuData.fillMaterials[kStencil],
                attr_map_stencil);
  _buildAttrMap(gpuData.getGpuId(),
                _propBufLocState.vboProps,
                *gpuData.fillMaterials[kCover],
                attr_map_cover);
  gpuData.fillPrimitiveAssemblies.push_back(
      gpuData.getResourceManager().createPrimitiveAssembly(
          "PolyMark (Fill, Stencil)",
          gfx::PrimitiveTopology::kTriangleFan,
          *gpuData.fillMaterials[kStencil],
          attr_map_stencil,
          nullptr));
  gpuData.fillPrimitiveAssemblies.push_back(
      gpuData.getResourceManager().createPrimitiveAssembly(
          "PolyMark (Fill, Cover)",
          gfx::PrimitiveTopology::kTriangleFan,
          *gpuData.fillMaterials[kCover],
          attr_map_cover,
          nullptr));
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
          "PolyMark (Stroke)",
          gfx::PrimitiveTopology::kLineStripAdjacency,
          *gpuData.strokeMaterials[0],
          attrMap,
          nullptr));
}

void PolyMark::_setUniformAttributes(PerGpuData& gpuData) {
  RENDER_LOG_SCOPE();
  auto gpuId = gpuData.getGpuId();
  CHECK(_dataPtr);
  auto polyTable = std::dynamic_pointer_cast<BaseQueryPolyDataTable>(_dataPtr);
  CHECK(polyTable);
  if (!gpuData.fillMaterials.empty()) {
    auto& stencil_material = *gpuData.fillMaterials[kStencil];
    stencil_material.clearResourceBindingCache();
    _setUniformAttributes(stencil_material, _usedFillPropsConst, true);

    auto& cover_material = *gpuData.fillMaterials[kCover];
    cover_material.clearResourceBindingCache();
    _setUniformAttributes(cover_material, _usedFillPropsConst, false);
    if (_propBufLocState.ssboProps.size()) {
      // the same ssbo should be used for all ssbo
      // props, so only need to grab from first one
      auto* ssbo = (*_propBufLocState.ssboProps.begin())
                       ->getSsboPtr(gpuId)
                       ->getShaderStorageBufferPtr();
      CHECK(ssbo);

      // Validate SSBO item counts
      auto indvbo_bounds = polyTable->getIndirectDrawVertexBuffer_bounds(gpuId);
      CHECK(indvbo_bounds);
      CHECK(ssbo->getLayoutManager().numItems() == indvbo_bounds->numItems());

      cover_material.bindShaderStorageBufferToBlock(getFillBlockName(), ssbo);
    }
  }
  if (!gpuData.strokeMaterials.empty()) {
    auto& strokeMaterial = *gpuData.strokeMaterials[0];
    strokeMaterial.clearResourceBindingCache();
    _setUniformAttributes(strokeMaterial, _usedStrokePropsConst, false);

    if (_propBufLocState.ssboProps.size()) {
      // the same SSBO should be used for all SSBO
      // props, so only need to grab from first one
      auto* ssbo = (*_propBufLocState.ssboProps.begin())
                       ->getSsboPtr(gpuId)
                       ->getShaderStorageBufferPtr();
      CHECK(ssbo);

      // Validate SSBO item counts
      auto indvbo_lines = polyTable->getIndirectDrawVertexBuffer_lines(gpuId);
      CHECK(indvbo_lines);
      CHECK(ssbo->getLayoutManager().numItems() == indvbo_lines->numItems());

      strokeMaterial.bindShaderStorageBufferToBlock(getStrokeBlockName(), ssbo);
      strokeMaterial.setUniformAttribute("uSSBOIndexBase", static_cast<int32_t>(0));
    }
  }
}

void PolyMark::_setUniformAttributes(GfxDriver::Material& activeMaterial,
                                     const BaseRenderPropertyConstSet& props,
                                     const bool is_stencil_pass) {
  RENDER_LOG_SCOPE();

  if (!is_stencil_pass) {
    for (auto prop : _propBufLocState.vboProps) {
      if (props.find(prop) != props.end() &&
          activeMaterial.hasVertexAttribute(prop->getName())) {
        const auto& scaleRefPtr = prop->getScaleReference();
        if (scaleRefPtr != nullptr) {
          RENDER_LOG() << "bind vbo property: " << prop->getName();
          scaleRefPtr->bindUniforms(activeMaterial, "_" + prop->getName());
        }
      }
    }

    for (auto prop : _propBufLocState.ssboProps) {
      if (props.find(prop) != props.end()) {
        const auto& scaleRefPtr = prop->getScaleReference();
        if (scaleRefPtr != nullptr) {
          RENDER_LOG() << "bind ssbo property: " << prop->getName();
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

        prop->setUniformAttribute(activeMaterial, prop->getName());
      }
    }

    for (auto prop : _propBufLocState.decimalProps) {
      if (props.find(prop) != props.end()) {
        prop->setDecimalScaleUniformAttribute(activeMaterial);
      }
    }

    BaseMark::_bindIDPropUniformAttributes(activeMaterial);
  }

  BaseMark::_setProjectionUniformAttributes(activeMaterial);

  activeMaterial.setUniformAttribute("uViewProjMatrix",
                                     _ctx.getViewProjMatrix().getDataArrayRef());
  if (hasProjection()) {
    activeMaterial.setViewportAttributes(0, 0, _ctx.getWidth(), _ctx.getHeight());
  }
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
                    const PerGpuData& markGpuData,
                    GfxDriver::Framebuffer& framebuffer) {
  RENDER_LOG_SCOPE_P(deviceContext.getGpuId());
  // NOTE: shader should have been updated before calling this
  CHECK(_dataPtr);
  auto polyTable = std::dynamic_pointer_cast<BaseQueryPolyDataTable>(_dataPtr);
  CHECK(polyTable);

  // TODO(scb): clear attachment in beginRenderPass
  deviceContext.clearDepthAttachmentToZero();

  auto const& root_gpu_data = markGpuData.getRootPerGpuData();
  auto& cmd_list = root_gpu_data.getCommandList();

  if (!markGpuData.fillMaterials.empty()) {
    CHECK(!markGpuData.fillPrimitiveAssemblies.empty());
    auto const gpuId = deviceContext.getGpuId();
    auto const* vbo = markGpuData.fillPrimitiveAssemblies[0]->getVertexBuffer();
    CHECK(vbo);
    auto const* indvbo_polys = polyTable->getIndirectDrawVertexBuffer_polys(gpuId);
    CHECK(indvbo_polys);
    auto const* indvbo_bounds = polyTable->getIndirectDrawVertexBuffer_bounds(gpuId);
    CHECK(indvbo_bounds);

    auto const& rowsAndPolysPerRenderGroup =
        polyTable->getRowsAndPolysPerRenderGroup(gpuId);

    auto const numPolys = indvbo_bounds->numItems();
    // TODO(scb) use push constant [BE-5366]
    markGpuData.fillMaterials[kCover]->setUniformAttribute(
        "totalNumPolys", static_cast<uint32_t>(numPolys));

    auto& render_pass =
        root_gpu_data.getCommonRenderPass(CommonRenderPassType::kDepthStencilThenAll);

    // TODO(scb): clear attachment in beginRenderPass
    deviceContext.clearStencilAttachmentToZero();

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

        // set SSBO index base
        if (_propBufLocState.ssboProps.size()) {
          // TODO(scb) use push constant [BE-5366]
          markGpuData.fillMaterials[kCover]->setUniformAttribute(
              "uSSBOIndexBase", static_cast<int32_t>(boundsStart));
        }

        cmd_list.beginRenderPass(render_pass, framebuffer, false)
            .drawIndirect(*markGpuData.pipelines[kStencil],
                          *vbo,
                          *indvbo_polys,
                          numPolyFans,
                          polyFanStart)
            .nextSubpass()
            .drawIndirect(*markGpuData.pipelines[kCover],
                          *vbo,
                          *indvbo_bounds,
                          numBounds,
                          boundsStart)
            .endRenderPass()
            .flush();

        polyFanStart += numPolyFans;
        boundsStart += numBounds;
      }
    } else {
      //
      // No render groups defined
      // Render all the polys and bounds in one pass this may result in overlap artifacts
      //
      cmd_list.beginRenderPass(render_pass, framebuffer, false)
          .drawIndirect(*markGpuData.pipelines[kStencil],
                        *vbo,
                        *indvbo_polys,
                        indvbo_polys->numItems())
          .nextSubpass()
          .drawIndirect(*markGpuData.pipelines[kCover],
                        *vbo,
                        *indvbo_bounds,
                        indvbo_bounds->numItems())
          .endRenderPass()
          .flush();
    }
  }

  // now draw outlines

  if (!markGpuData.strokeMaterials.empty()) {
    // reset the ubo to null and re-grab if there are stroke-related props in it
    CHECK(!markGpuData.strokePrimitiveAssemblies.empty());

    auto const gpuId = deviceContext.getGpuId();
    auto* vbo = markGpuData.strokePrimitiveAssemblies[0]->getVertexBuffer();
    CHECK(vbo);
    auto* indvbo_lines = polyTable->getIndirectDrawVertexBuffer_lines(gpuId);
    CHECK(indvbo_lines);

    // TODO(scb) use push constant [BE-5366]
    auto const numItems = indvbo_lines->numItems();
    markGpuData.strokeMaterials[0]->setUniformAttribute<int>("totalNumItems",
                                                             static_cast<int>(numItems));

    cmd_list
        .beginRenderPass(
            root_gpu_data.getCommonRenderPass(CommonRenderPassType::kAllAttachments),
            framebuffer,
            false)
        .drawIndirect(*markGpuData.pipelines[kOutline], *vbo, *indvbo_lines, numItems)
        .endRenderPass()
        .flush();
  }

  return true;
}

PolyMark::operator std::string() const {
  return "PolyMark " + std::string(_ctx.getRenderSession());
}

}  // namespace QueryRenderer
