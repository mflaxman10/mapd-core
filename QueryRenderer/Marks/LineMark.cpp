#include "QueryRenderer/Marks/LineMark.h"

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Data/QueryLineDataTable.h"
#include "QueryRenderer/Marks/MarkProjectionShaderPolicy.h"
#include "QueryRenderer/Marks/Utils.h"
#include "QueryRenderer/Projections/Projection.h"
#include "Shared/scope.h"

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::ShaderStage;
using ShaderBuilder = ::GfxDriver::ShaderManager::Builder;
using ::GfxDriver::ShaderBlockLayout;
using ::GfxDriver::VboLayoutAttrToShaderAttrMap;
using ::GfxDriver::GL::OpenGLContext;

namespace {
inline std::string getLineBlockName() {
  return "LineData";
}
}  // namespace

LineMark::LineMark(const JSONLocation& obj_loc, QueryRendererContext& ctx)
    : BaseMark(GeomType::LINES, ctx, obj_loc, QueryDataTableBaseType::LINE, true)
    , _strokeColor(this, "strokeColor", ctx, true, true)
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
  _usedPropsConst.insert(_usedProps.begin(), _usedProps.end());
  _initPropertiesFromJSONObj(obj_loc, true, true);
  _initTransformsFromJSONObj(obj_loc, getCoordProps());
  _initGpuResources(_ctx, true);
  _jsonPath = obj_loc.getPathRef();
  _updateShader();
}

LineMark::~LineMark() {}

BaseRenderPropertyConstSet LineMark::_getUsedProps() const {
  return _usedPropsConst;
}

void LineMark::_initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                          const bool dataChanged,
                                          const bool init) {
  const auto prop_loc = obj_loc.getMember(JSONSchema_v1::Marks::kPropertiesProp);
  RUNTIME_EX_ASSERT(
      prop_loc.isValid(),
      RapidJSONUtils::createJsonParseError(
          prop_loc,
          "Line mark objects must have a \"" +
              std::string(JSONSchema_v1::Marks::kPropertiesProp) + "\" property."));

  auto prevPath = _propertiesJsonPath;
  _propertiesJsonPath = prop_loc.getPathRef();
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
              "\"" + _x.getName() + "\" mark property must exist for line marks."));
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
              "\"" + _y.getName() + "\" mark property must exist for line marks."));
        });

    initPropFunc(prop_loc,
                 &_opacity,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const JSONLocation&) { _opacity.initializeValue(1.0f); });

    initPropFunc(prop_loc,
                 &_strokeWidth,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const JSONLocation&) { _strokeWidth.initializeValue(0); });

    initPropFunc(prop_loc,
                 &_strokeOpacity,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const JSONLocation&) { _strokeOpacity.initializeValue(1.0f); });

    // validate the opacities with accumulation rendering
    // opacity/strokeOpacity must be a uniform set to 1.0 if accumulation
    // is activated on the strokeColor
    // TODO(croot): use opacity as a weight when accumulating
    // NOTE: as of 02/22/2018, accumulation rendering has not been activated
    // for lines, but leaving the following check preemptively.
    // TODO(scb): Boilerplate to move into scale builder validation
    const auto& strokeColorScale = _strokeColor.getScaleReference();
    RUNTIME_EX_ASSERT(
        !strokeColorScale ||
            strokeColorScale->getAccumulatorType() == AccumulatorType::kUndefined ||
            (!_opacity.isDataDriven() && _opacity.getUniformValue() >= 1.0f &&
             !_strokeOpacity.isDataDriven() && _strokeOpacity.getUniformValue() >= 1.0f),
        RapidJSONUtils::createJsonParseError(
            prop_loc,
            "Color property \"" + _strokeColor.getName() +
                "\" is referencing an accumulator scale. The \"" + _opacity.getName() +
                "\" and \"" + _strokeOpacity.getName() +
                "\" properties need to be explicitly set to 1 (without a scale "
                "reference) or removed "
                "from the vega. Opacities < 1 are currently unsupported with "
                "accumulation rendering."));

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

    if (_strokeColor.getColorType() != prevStrokeColorType) {
      setShaderDirty();
    }

    _initIds(dataChanged);

    if (init || dataChanged) {
      _updateProps(_getUsedProps());
    }
  }
}

void LineMark::_buildShaders(ShaderBuilderVector& builders,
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

  // setup the geom shader for potential accumulation rendering
  builders[2]->replaceFirstTag("doStrokeAccum",
                               std::to_string(_strokeColor.hasAccumulator()));

  // Inject all the remaining code
  BaseMark::_insertPropertyCodeInShaderBuilders(builders,
                                                props,
                                                MarkProjectionShaderPolicy({&_x, &_y}),
                                                &ssboName,
                                                &ssboInstanceName);
}

void LineMark::_dataRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr) {
  if (!_shaderDirty && _perGpuData.size() &&
      (refEventType == RefEventType::UPDATE || refEventType == RefEventType::REPLACE)) {
    auto dataPtr = std::dynamic_pointer_cast<BaseQueryDataTableSQLJSON>(refObjPtr);
    if (dataPtr) {
      if (dataPtr->hasLayoutChanged(QDTLayoutChangedFlags::kSsboContents)) {
        setShaderDirty();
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
  RENDER_LOG_SCOPE();
  if (!_shaderDirty || !_perGpuData.size() || _isEmpty || !_ctx.isReadyForRender(*this)) {
    // early out
    RENDER_LOG() << "nothing to do";
    return;
  }
  RENDER_LOG() << "building shaders";

  // TODO(scb): If stroke is disabled the Mark should be skipped entirely. We need to add
  // an API to allow the renderer to check if a Mark should be processed at all. We may
  // also want to log the reason behind a Mark not rendering if it exists in the Vega as
  // a debugging tool for users.
  bool do_stroke = _doStroke();
  auto& shader_mgr = _ctx.getShaderManager();
  if (do_stroke) {
    auto builders = shader_mgr.createBuilderVector({{"Marks/lineTemplate.vert"},
                                                    {"Marks/lineTemplate.frag"},
                                                    {"Marks/lineTemplate.geom"}});

    _buildShaders(builders, _usedPropsConst, getLineBlockName(), "lineData");

    // Line only has subroutines in the vertex and fragment shaders
    _buildSubroutineBindings(*builders[0]);
    _buildSubroutineBindings(*builders[1]);

    _ctx.clearMarkShaders(*this);
    _ctx.buildMarkShaders(
        *this, MarkGpuResourceSlot::kStroke, "LineMark Stroke", std::move(builders));
  }

  // TODO(croot): should check the shader block layout attached
  // to the uniform buffer with that in the shader when the GLShader
  // is fixed to parse the shader code to add uniform interface block
  // attrs in the order they're defined in the shader because there
  // doesn't seem to be an opengl api to get those in order.

  // TODO(croot): should I make make the current thread
  // have an inactive renderer?

  _shaderDirty = false;

  // set the props dirty to force a rebind with the new shader
  setPropsDirty();
}

void LineMark::_buildPipelineDescriptors() {
  if (!_pipelineDescriptor) {
    _pipelineDescriptor = std::make_unique<gfx::PipelineDescriptor>();
    CHECK(_pipelineDescriptor);
  }

  _pipelineDescriptor->setEnableMultisample(!hasAccumulator());
}

void LineMark::_buildPipelines(PerGpuData& perGpuData) {
  CHECK(perGpuData.strokePrimitiveAssemblies.size());
  CHECK(perGpuData.strokePrimitiveAssemblies[0]);
  CHECK(perGpuData.strokeMaterials.size());
  CHECK(perGpuData.strokeMaterials[0]);

  perGpuData.destroyPipelines();

  CHECK(_dataPtr);
  auto line_table = std::dynamic_pointer_cast<BaseQueryLineDataTable>(_dataPtr);
  CHECK(line_table);

  auto gpu_id = perGpuData.getGpuId();
  auto indirect_ibo = line_table->getIndirectDrawIndexBuffer(gpu_id);
  if (indirect_ibo) {
    perGpuData.pipelines.push_back(perGpuData.getResourceManager().createPipeline(
        "LineMark Stroke",
        _pipelineDescriptor.get(),
        perGpuData.strokeMaterials[0].get(),
        perGpuData.strokePrimitiveAssemblies[0].get(),
        nullptr,
        indirect_ibo));
  } else {
    auto indirect_vbo = line_table->getIndirectDrawVertexBuffer(gpu_id);
    CHECK(indirect_vbo);
    perGpuData.pipelines.push_back(perGpuData.getResourceManager().createPipeline(
        "LineMark Stroke",
        _pipelineDescriptor.get(),
        perGpuData.strokeMaterials[0].get(),
        perGpuData.strokePrimitiveAssemblies[0].get(),
        indirect_vbo,
        nullptr));
  }
}

void LineMark::_buildPrimitiveAssemblyData(
    const GpuId& gpuId,
    const BaseRenderPropertyConstSet& vboProps,
    const QueryDataTableShPtr& dataPtr,
    GfxDriver::Material& activeMaterial,
    GfxDriver::VboLayoutAttrToShaderAttrMap& attrMap,
    GfxDriver::IndexBuffer*& ibo) {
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
  ibo = lineTable->getIndexBuffer(gpuId);
}

void LineMark::_buildStrokePrimitiveAssemblies(PerGpuData& gpuData) {
  CHECK(!gpuData.strokeMaterials.empty());
  VboLayoutAttrToShaderAttrMap attrMap;
  GfxDriver::IndexBuffer* ibo = nullptr;
  _buildPrimitiveAssemblyData(gpuData.getGpuId(),
                              _propBufLocState.vboProps,
                              _dataPtr,
                              *gpuData.strokeMaterials[0],
                              attrMap,
                              ibo);
  gpuData.strokePrimitiveAssemblies.clear();
  gpuData.strokePrimitiveAssemblies.push_back(
      gpuData.getResourceManager().createPrimitiveAssembly(
          "LineMark", *gpuData.strokeMaterials[0], attrMap, ibo));
}

void LineMark::_buildSubroutineBindings(ShaderBuilder& builder) {
  for (const auto prop : _propBufLocState.vboProps) {
    if (_usedPropsConst.find(prop) != _usedPropsConst.end()) {
      const auto& scaleRefPtr = prop->getScaleReference();
      if (scaleRefPtr != nullptr) {
        scaleRefPtr->buildSubroutineBindings(builder, "_" + prop->getName());
      }
    }
  }

  for (auto prop : _propBufLocState.ssboProps) {
    if (_usedPropsConst.find(prop) != _usedPropsConst.end()) {
      const auto& scaleRefPtr = prop->getScaleReference();
      if (scaleRefPtr != nullptr) {
        scaleRefPtr->buildSubroutineBindings(builder, "_" + prop->getName());
      }
    }
  }

  for (auto prop : _propBufLocState.uniformProps) {
    const auto& scaleRefPtr = prop->getScaleReference();
    if (scaleRefPtr != nullptr) {
      scaleRefPtr->buildSubroutineBindings(builder, "_" + prop->getName());
    }
  }
  BaseMark::_setColorConvertSubroutines(builder, _strokeColor);
}

void LineMark::_bindUniformProperties(GfxDriver::Material& activeMaterial,
                                      const BaseRenderPropertyConstSet& props) {
  RENDER_LOG_SCOPE();
  for (const auto prop : _propBufLocState.vboProps) {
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
    const auto& scaleRefPtr = prop->getScaleReference();
    if (scaleRefPtr != nullptr) {
      scaleRefPtr->bindUniforms(activeMaterial, "_" + prop->getName());
    }

    prop->setUniformAttribute(activeMaterial, prop->getName());
  }

  for (auto prop : _propBufLocState.decimalProps) {
    if (props.find(prop) != props.end()) {
      prop->setDecimalScaleUniformAttribute(activeMaterial);
    }
  }

  BaseMark::_bindIDPropUniformAttributes(activeMaterial);
  BaseMark::_setProjectionUniformAttributes(activeMaterial);

  activeMaterial.setUniformAttribute("uViewProjMatrix",
                                     _ctx.getViewProjMatrix().getDataArrayRef());
}

void LineMark::_updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                                 const std::set<GpuId>& usedGpus,
                                                 const std::set<GpuId>& unusedGpus) {
  for (auto prop : _usedProps) {
    prop->initGpuResources(ctx, usedGpus, unusedGpus);
  }
}

bool LineMark::draw(const GfxDriver::DeviceContext& deviceContext,
                    const PerGpuData& markGpuData) {
  RENDER_LOG_SCOPE_P(deviceContext.getGpuId());
  // NOTE: shader should have been updated before calling this
  auto gl_context = OpenGLContext::getGLFromDevice(deviceContext);

  CHECK(_dataPtr);
  QueryLineDataTableShPtr lineTable =
      std::dynamic_pointer_cast<BaseQueryLineDataTable>(_dataPtr);
  CHECK(lineTable);

  // draw lines
  if (markGpuData.strokeMaterials.empty()) {
    return true;
  }
  CHECK(!markGpuData.strokePrimitiveAssemblies.empty());

  const GfxDriver::ShaderStorageBuffer* ssbo = nullptr;

  ScopeGuard const unbind = [&] {
    gl_context->unbindPipeline();
    if (ssbo) {
      markGpuData.strokeMaterials[0]->bindShaderStorageBufferToBlock(getLineBlockName(),
                                                                     nullptr);
    }
  };

  // set the viewport in the shader, the viewport is
  // needed to do screen-space line widths
  markGpuData.strokeMaterials[0]->setViewportAttributes(
      0, 0, _ctx.getWidth(), _ctx.getHeight());

  // NOTE: the ibo will be bound with the vao object
  _bindUniformProperties(*markGpuData.strokeMaterials[0], _usedPropsConst);

  auto const gpuId = deviceContext.getGpuId();

  // ssbo?
  if (_propBufLocState.ssboProps.size()) {
    // the same ssbo should be used for all ssbo
    // props, so only need to grab from first one
    ssbo = (*_propBufLocState.ssboProps.begin())
               ->getSsboPtr(gpuId)
               ->getShaderStorageBufferPtr();
    CHECK(ssbo);

    markGpuData.strokeMaterials[0]->setUniformAttribute("uSSBOIndexBase",
                                                        static_cast<int32_t>(0));
    markGpuData.strokeMaterials[0]->bindShaderStorageBufferToBlock(getLineBlockName(),
                                                                   ssbo);
  }

  gl_context->bindPipeline(*markGpuData.pipelines[0]);

  auto indibo = lineTable->getIndirectDrawIndexBuffer(gpuId);
  if (indibo) {
    gl_context->drawIndirectIndexBuffers(GL_LINE_STRIP_ADJACENCY);
  } else {
    gl_context->drawIndirectVertexBuffers(GL_LINE_STRIP_ADJACENCY);
  }

  return true;
}

LineMark::operator std::string() const {
  return "LineMark " + std::string(_ctx.getRenderSession());
}

};  // namespace QueryRenderer
