#include "LineMark.h"
#include "Utils.h"

#include <GfxDriver/Drivers/GL/GLResourceManager.h>
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/ShaderCompiler/ShaderManager.h>

#include "../Data/QueryLineDataTable.h"
#include "../Projections/Projection.h"
#include "../Utils/ShaderUtils.h"
#include "MarkProjectionShaderPolicy.h"

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::ShaderStage;
using ::GfxDriver::GL::GLIndexBufferShPtr;
using ::GfxDriver::GL::GLShaderBlockLayout;
using ::GfxDriver::GL::OpenGLContext;
using ::GfxDriver::GL::VboLayoutAttrToShaderAttrMap;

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
  if (!_shaderDirty || !_perGpuData.size() || _isEmpty || !_ctx.isReadyForRender(*this)) {
    // early out
    return;
  }

  ShaderBuilderVector builders;
  std::array<std::string, 3> shaders;
#if HAVE_SPIRV
  std::array<GfxDriver::spirv_t, 3> spirv;
#endif
  // TODO(scb): If stroke is disabled the Mark should be skipped entirely. We need to add
  // an API to allow the renderer to check if a Mark should be processed at all. We may
  // also want to log the reason behind a Mark not rendering if it exists in the Vega as
  // a debugging tool for users.
  bool do_stroke = _doStroke();
  auto& shader_mgr = _ctx.getShaderManager();
  if (do_stroke) {
    builders = vector_from_initializer_list<ShaderBuilderUqPtr>(
        {shader_mgr.createBuilder("Marks/lineTemplate.vert", ShaderStage::kVertex),
         shader_mgr.createBuilder("Marks/lineTemplate.frag", ShaderStage::kFragment),
         shader_mgr.createBuilder("Marks/lineTemplate.geom", ShaderStage::kGeometry)});
    _buildShaders(builders, _usedPropsConst, getLineBlockName(), "lineData");
    _buildSubroutineBindings(*builders[0]);
    _buildSubroutineBindings(*builders[1]);
#ifndef HAVE_SPIRV
    shaders = {shader_mgr.buildGlsl(*builders[0]),
               shader_mgr.buildGlsl(*builders[1]),
               shader_mgr.buildGlsl(*builders[2])};
#else
    spirv = {shader_mgr.buildSpirv(*builders[0]),
             shader_mgr.buildSpirv(*builders[1]),
             shader_mgr.buildSpirv(*builders[2])};
#endif
  }

  ::GfxDriver::DeviceContext::ContextGuard ctx_guard(nullptr, true);
  for (auto& itr : _perGpuData) {
    auto& qrmGpuData = itr.second.getRootPerGpuData();
    ctx_guard.activate(&qrmGpuData.getDeviceContext());

    if (do_stroke) {
#ifndef HAVE_SPIRV
      itr.second.strokeShaderPtr = qrmGpuData.getResourceManager().createShader(
          shaders[0], shaders[1], shaders[2]);
      itr.second.strokeShaderPtr->setSubroutines(
          shader_mgr.mergeSubroutineMaps(builders));
#else
      itr.second.strokeShaderPtr =
          qrmGpuData.getResourceManager().createShader(spirv[0], spirv[1], spirv[2]);
#endif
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

  _shaderDirty = false;

  // set the props dirty to force a rebind with the new shader
  setPropsDirty();
}

void LineMark::_buildVAOData(const GpuId& gpuId,
                             const BaseRenderPropertyConstSet& vboProps,
                             const QueryDataTableShPtr& dataPtr,
                             ::GfxDriver::GL::GLShader* activeShader,
                             ::GfxDriver::GL::VboLayoutAttrToShaderAttrMap& attrMap,
                             ::GfxDriver::GL::GLIndexBufferShPtr& ibo) {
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

void LineMark::_buildStrokeVAO(PerGpuData& gpuData) {
  VboLayoutAttrToShaderAttrMap attrMap;
  GLIndexBufferShPtr ibo;
  _buildVAOData(gpuData.getGpuId(),
                _propBufLocState.vboProps,
                _dataPtr,
                gpuData.strokeShaderPtr.get(),
                attrMap,
                ibo);
  gpuData.strokeVaoPtr = gpuData.getResourceManager().createVertexArray(attrMap, ibo);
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

void LineMark::_bindUniformProperties(::GfxDriver::GL::GLShader* activeShader,
                                      const BaseRenderPropertyConstSet& props) {
  for (const auto prop : _propBufLocState.vboProps) {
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
    const auto& scaleRefPtr = prop->getScaleReference();
    if (scaleRefPtr != nullptr) {
      scaleRefPtr->bindUniforms(*activeShader, "_" + prop->getName());
    }

    if (activeShader->hasUniformAttribute(prop->getName())) {
      prop->bindUniformToRenderer(activeShader, prop->getName());
    }
  }

  for (auto prop : _propBufLocState.decimalProps) {
    if (props.find(prop) != props.end()) {
      prop->bindUniformScaleToRenderer(activeShader);
    }
  }
  activeShader->bindSubroutines();  // Non-Spirv only

  BaseMark::_bindIDPropUniformAttributes(activeShader);
  BaseMark::_bindUniformProperties(activeShader);

  activeShader->setUniformAttribute("uViewProjMatrix",
                                    _ctx.getViewProjMatrix().getDataArrayRef());
}

void LineMark::_updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                                 const std::set<GpuId>& usedGpus,
                                                 const std::set<GpuId>& unusedGpus) {
  for (auto prop : _usedProps) {
    prop->initGpuResources(ctx, usedGpus, unusedGpus);
  }
}

bool LineMark::draw(::GfxDriver::GL::OpenGLContext* glContext, const GpuId& gpuId) {
  // NOTE: shader should have been updated before calling this
  auto itr = _perGpuData.find(gpuId);
  if (itr == _perGpuData.end() || _isEmpty) {
    return false;
  }

  auto& qrmGpuData = itr->second.getRootPerGpuData();
  CHECK(&qrmGpuData.getDeviceContext() == glContext);

  CHECK(_dataPtr);
  QueryLineDataTableShPtr lineTable =
      std::dynamic_pointer_cast<BaseQueryLineDataTable>(_dataPtr);
  CHECK(lineTable);

  ::GfxDriver::GL::GLShaderStorageBufferShPtr ssbo;

  // draw lines
  if (itr->second.strokeShaderPtr) {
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
    _bindUniformProperties(itr->second.strokeShaderPtr.get(), _usedPropsConst);

    if (_propBufLocState.ssboProps.size()) {
      // the same ssbo should be used for all ssbo props, so only need to grab
      // from first one
      ssbo = (*_propBufLocState.ssboProps.begin())
                 ->getSsboPtr(gpuId)
                 ->getGLShaderStorageBufferPtr();

      glContext->bindShaderStorageBuffer(ssbo);
      itr->second.strokeShaderPtr->setUniformAttribute("uSSBOIndexBase", (int)0);
    }

    auto indvbo = lineTable->getGLIndirectDrawVertexBuffer(gpuId).lock();

    CHECK(indvbo);
    glContext->bindIndirectDrawBuffer(indvbo);

    auto indibo = lineTable->getGLIndirectDrawIndexBuffer(gpuId).lock();

    if (indibo) {
      glContext->bindIndirectDrawBuffer(indibo);
      if (ssbo) {
        itr->second.strokeShaderPtr->bindShaderStorageBufferToBlock(getLineBlockName(),
                                                                    ssbo);
      }
      glContext->drawIndirectIndexBuffers(GL_LINE_STRIP_ADJACENCY);
    } else {
      if (ssbo) {
        itr->second.strokeShaderPtr->bindShaderStorageBufferToBlock(getLineBlockName(),
                                                                    ssbo);
      }
      glContext->drawIndirectVertexBuffers(GL_LINE_STRIP_ADJACENCY);
    }
  }

  return true;
}

LineMark::operator std::string() const {
  return "LineMark " + std::string(_ctx.getRenderSession());
}

};  // namespace QueryRenderer
