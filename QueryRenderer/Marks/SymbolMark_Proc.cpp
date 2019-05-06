#include "SymbolMark_Proc.h"
#include <GfxDriver/Drivers/GL/GLProfiler.h>
#include <GfxDriver/Drivers/GL/GLResourceManager.h>
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/ShaderCompiler/ShaderManager.h>
#include <Shared/scope.h>
#include <boost/algorithm/string/find.hpp>
#include "../Projections/Projection.h"
#include "../Utils/ShaderUtils.h"
#include "MarkProjectionShaderPolicy.h"
#include "Utils.h"

#include <iterator>
#include <regex>

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::ShaderStage;
using ::GfxDriver::GL::GLShader;
using ::GfxDriver::GL::OpenGLContext;
using ::GfxDriver::GL::VboLayoutAttrToShaderAttrMap;

namespace {

// This determines if the shape is constant or scale mapped
bool isEnumExplicitlyDefined(const EnumRenderProperty& enumProp, int gpuId = -1) {
  if (gpuId >= 0) {
    return !enumProp.usesScaleConfig() && !enumProp.hasVboPtr(gpuId) &&
           !enumProp.hasSsboPtr(gpuId);
  } else {
    return !enumProp.usesScaleConfig() && !enumProp.hasVboPtr() && !enumProp.hasSsboPtr();
  }
}

SymbolMark_Proc::CoordDimensionTypes getPosAndDimensionTypes(
    const rapidjson::Pointer& xJsonPath,
    const rapidjson::Pointer& x2JsonPath,
    const rapidjson::Pointer& xcJsonPath,
    const rapidjson::Pointer& yJsonPath,
    const rapidjson::Pointer& y2JsonPath,
    const rapidjson::Pointer& ycJsonPath) {
  SymbolMark_Proc::CoordinateType x(SymbolMark_Proc::CoordinateType::PRIMARY),
      y(SymbolMark_Proc::CoordinateType::PRIMARY);
  SymbolMark_Proc::DimensionType width(SymbolMark_Proc::DimensionType::VALUE),
      height(SymbolMark_Proc::DimensionType::VALUE);

  if (!RapidJSONUtils::isValidPath(xJsonPath)) {
    if (RapidJSONUtils::isValidPath(x2JsonPath)) {
      x = SymbolMark_Proc::CoordinateType::SECONDARY;
    } else if (RapidJSONUtils::isValidPath(xcJsonPath)) {
      x = SymbolMark_Proc::CoordinateType::CENTER;
    }
  } else if (RapidJSONUtils::isValidPath(x2JsonPath)) {
    width = SymbolMark_Proc::DimensionType::COORDS;
  }

  if (!RapidJSONUtils::isValidPath(yJsonPath)) {
    if (RapidJSONUtils::isValidPath(y2JsonPath)) {
      y = SymbolMark_Proc::CoordinateType::SECONDARY;
    } else if (RapidJSONUtils::isValidPath(ycJsonPath)) {
      y = SymbolMark_Proc::CoordinateType::CENTER;
    }
  } else if (RapidJSONUtils::isValidPath(y2JsonPath)) {
    height = SymbolMark_Proc::DimensionType::COORDS;
  }

  return {x, y, width, height};
}

const RenderProperty<float>* getPropFromCoordType(
    const SymbolMark_Proc::CoordinateType coord_type,
    const RenderProperty<float>& primary,
    const RenderProperty<float>& secondary,
    const RenderProperty<float>& center) {
  switch (coord_type) {
    case SymbolMark_Proc::CoordinateType::PRIMARY:
      return &primary;
    case SymbolMark_Proc::CoordinateType::SECONDARY:
      return &secondary;
    case SymbolMark_Proc::CoordinateType::CENTER:
      return &center;
  }
  CHECK(false);
  return nullptr;
}
}  // namespace

SymbolMark_Proc::SymbolMark_Proc(const JSONLocation& obj_loc, QueryRendererContext& ctx)
    : BaseMark(GeomType::SYMBOLS, ctx, obj_loc, QueryDataTableBaseType::BASIC_VBO, false)
    , _shape(this,
             "shape",
             QueryDataType::SYMBOL_SHAPE_ENUM,
             ctx,
             true,
             true,
             false,
             convertStringToSymbolShapeEnum)
    ,  // lineJoin, do not support scales at first
    _x2(this, "x2", ctx)
    , _xc(this, "xc", ctx)
    , _y2(this, "y2", ctx)
    , _yc(this, "yc", ctx)
    , _width(this, "width", ctx)
    , _height(this, "height", ctx)
    , _fillColor(this, "fillColor", ctx)
    , _fillOpacity(this, "fillOpacity", ctx)
    , _strokeColor(this, "strokeColor", ctx, true, false)
    , _strokeWidth(this, "strokeWidth", ctx)
    , _strokeOpacity(this, "strokeOpacity", ctx)
    ,

    _posDimTypes({CoordinateType::PRIMARY,
                  CoordinateType::PRIMARY,
                  DimensionType::VALUE,
                  DimensionType::VALUE}) {
  _usedProps = {&_shape,
                &_x,
                &_x2,
                &_xc,
                &_y,
                &_y2,
                &_yc,
                &_width,
                &_height,
                &_opacity,
                &_fillColor,
                &_fillOpacity,
                &_strokeColor,
                &_strokeWidth,
                &_strokeOpacity};

  _usedPropsConst.insert(_usedProps.cbegin(), _usedProps.cend());

  _initPropertiesFromJSONObj(obj_loc, true, true);
  _initTransformsFromJSONObj(obj_loc, getCoordProps());
  _initGpuResources(_ctx, true);
  _jsonPath = obj_loc.getPathRef();
  _updateShader();
}

SymbolMark_Proc::~SymbolMark_Proc() {}

BaseRenderPropertyConstSet SymbolMark_Proc::_getUsedProps() const {
  return _usedPropsConst;
}

void SymbolMark_Proc::_initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                                 const bool dataChanged,
                                                 const bool init) {
  const auto prop_loc = obj_loc.getMember(JSONSchema_v1::Marks::kPropertiesProp);
  RUNTIME_EX_ASSERT(prop_loc.isValid(),
                    RapidJSONUtils::createJsonParseError(
                        obj_loc, "Mark objects must have a \"properties\" property."));

  const auto prevPath = _propertiesJsonPath;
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

    const auto preIsStaticShape = isEnumExplicitlyDefined(_shape);
    auto preShape = static_cast<int>(SymbolShapeType::CIRCLE);
    if (preIsStaticShape) {
      preShape = _shape.getUniformValue();
    }

    initPropFunc(prop_loc,
                 &_shape,
                 [this](const std::string& propName, const JSONLocation& shape_loc) {
                   RUNTIME_EX_ASSERT(shape_loc.isObject() || shape_loc.isInt() ||
                                         shape_loc.isUint64() || shape_loc.isString(),
                                     RapidJSONUtils::createJsonParseError(
                                         shape_loc,
                                         "\"" + propName +
                                             "\" symbol mark property must be a "
                                             "scale/data references or an enum "
                                             "value (i.e. an int or a string)"));
                 },
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const JSONLocation&) {
                   // set default shape to "square"
                   _shape.initializeValue(static_cast<int>(SymbolShapeType::SQUARE));
                 });

    const auto isCurrStaticShape = isEnumExplicitlyDefined(_shape);
    if (preIsStaticShape != isCurrStaticShape) {
      setShaderDirty();
    } else if (isCurrStaticShape) {
      const auto currShape = _shape.getUniformValue();
      const auto circleVal = static_cast<int>(SymbolShapeType::CIRCLE);
      if (currShape != preShape && (currShape == circleVal || preShape == circleVal)) {
        setShaderDirty();
      }
    }

    initPropFunc(
        prop_loc,
        &_x,
        objNumCheck,
        [&](const JSONLocation&) {
          initPropFunc(prop_loc, &_x2, objNumCheck, nullptr, nullptr, nullptr, nullptr);
          _xc.clear();
        },
        nullptr,
        nullptr,
        [&](const JSONLocation&) {
          initPropFunc(prop_loc,
                       &_x2,
                       objNumCheck,
                       [&](const JSONLocation&) { _xc.clear(); },
                       nullptr,
                       nullptr,
                       [&](const JSONLocation&) {
                         initPropFunc(
                             prop_loc,
                             &_xc,
                             objNumCheck,
                             nullptr,
                             nullptr,
                             nullptr,
                             [this, &prop_loc](const JSONLocation&) {
                               THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
                                   prop_loc,
                                   "An \"" + _x.getName() + "\", \"" + _x2.getName() +
                                       "\", or \"" + _xc.getName() +
                                       "\" mark property must exist for symbol marks."));
                             });
                       });
        });

    initPropFunc(
        prop_loc,
        &_y,
        objNumCheck,
        [&](const JSONLocation&) {
          initPropFunc(prop_loc, &_y2, objNumCheck, nullptr, nullptr, nullptr, nullptr);
          _yc.clear();
        },
        nullptr,
        nullptr,
        [&](const JSONLocation&) {
          initPropFunc(prop_loc,
                       &_y2,
                       objNumCheck,
                       [&](const JSONLocation&) { _yc.clear(); },
                       nullptr,
                       nullptr,
                       [&](const JSONLocation&) {
                         initPropFunc(
                             prop_loc,
                             &_yc,
                             objNumCheck,
                             nullptr,
                             nullptr,
                             nullptr,
                             [this, &prop_loc](const JSONLocation&) {
                               THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
                                   prop_loc,
                                   "An \"" + _y.getName() + "\", \"" + _y2.getName() +
                                       "\", or \"" + _yc.getName() +
                                       "\" mark property must exist for symbol marks."));
                             });
                       });
        });

    if (!RapidJSONUtils::isValidPath(_x.getJsonPath()) ||
        !RapidJSONUtils::isValidPath(_x2.getJsonPath())) {
      initPropFunc(
          prop_loc,
          &_width,
          objNumCheck,
          nullptr,
          nullptr,
          nullptr,
          [this, &prop_loc](const JSONLocation&) {
            THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
                prop_loc,
                "A \"" + _width.getName() +
                    "\" mark property must exist for symbol marks if either the \"" +
                    _x.getName() + "\" or \"" + _x2.getName() + "\" aren't defined."));
          });
    } else {
      _width.clear();
    }

    if (!RapidJSONUtils::isValidPath(_y.getJsonPath()) ||
        !RapidJSONUtils::isValidPath(_y2.getJsonPath())) {
      initPropFunc(
          prop_loc,
          &_height,
          objNumCheck,
          nullptr,
          nullptr,
          nullptr,
          [this, &prop_loc](const JSONLocation&) {
            THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
                prop_loc,
                "A \"" + _height.getName() +
                    "\" mark property must exist for symbol marks if either the \"" +
                    _y.getName() + "\" or \"" + _y2.getName() + "\" aren't defined."));
          });
    } else {
      _height.clear();
    }

    auto posDimTypes = getPosAndDimensionTypes(_x.getJsonPath(),
                                               _x2.getJsonPath(),
                                               _xc.getJsonPath(),
                                               _y.getJsonPath(),
                                               _y2.getJsonPath(),
                                               _yc.getJsonPath());

    if (posDimTypes != _posDimTypes) {
      _posDimTypes = posDimTypes;
      setShaderDirty();
    }

    const bool preDoFill = _doFill();
    const bool preDoStroke = _doStroke();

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
                 &_opacity,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const JSONLocation&) { _opacity.initializeValue(1.0f); });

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

    if (_doFill() != preDoFill) {
      setShaderDirty();
    }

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

    if (_doStroke() != preDoStroke) {
      setShaderDirty();
    }

    _initIds(dataChanged);

    if (init || dataChanged) {
      _updateProps(_getUsedProps());
    }
  }
}

bool SymbolMark_Proc::_doFill() {
  return (_fillColor.isDataDriven() || _fillColor.getUniformValue().opacity() > 0) &&
         (_fillOpacity.isDataDriven() || _fillOpacity.getUniformValue() > 0) &&
         (_opacity.isDataDriven() || _opacity.getUniformValue() > 0);
}

bool SymbolMark_Proc::_doStroke() {
  return (_strokeWidth.isDataDriven() || _strokeWidth.getUniformValue() > 0) &&
         (_strokeColor.isDataDriven() || _strokeColor.getUniformValue().opacity() > 0) &&
         (_strokeOpacity.isDataDriven() || _strokeOpacity.getUniformValue() > 0) &&
         (_opacity.isDataDriven() || _opacity.getUniformValue() > 0);
}

bool SymbolMark_Proc::_doStandardBlend() {
  if (_width.isDataDriven() || _height.isDataDriven()) {
    return true;
  }
  auto sqlDataPtr = std::dynamic_pointer_cast<BaseQueryDataTableSQL>(_dataPtr);
  if (sqlDataPtr) {
    std::string sql_str = sqlDataPtr->getSqlQueryStr();
    // check if we're doing any type of pixel bin query
    std::regex pixel_bin_regex("(?:rect_|reg_hex_(?:horiz_|vert_))?pixel_bin(?:_x|_y)?");
    if (std::regex_search(sql_str, pixel_bin_regex)) {
      // verify that width in query matches mark width
      std::regex val_regex("(?:\\d|\\.)+");
      std::smatch fn_match;
      std::smatch val_match;
      std::string search_str = sql_str;
      // hex bins
      std::regex fn_regex(
          "reg_hex_(?:horiz_|vert_)pixel_bin(?:_x|_y)\\s*\\({1}(.*?,){6}");
      while (regex_search(search_str, fn_match, fn_regex)) {
        search_str = fn_match.suffix();
        if (regex_search(search_str, val_match, val_regex)) {
          if (std::stof(val_match[0]) != _width.getUniformValue()) {
            return true;
          }
        }
        search_str = val_match.suffix();
        if (regex_search(search_str, val_match, val_regex)) {
          if (std::stof(val_match[0]) != _height.getUniformValue()) {
            return true;
          }
        }
      }
      // rect bin x
      search_str = sql_str;
      fn_regex = "rect_pixel_bin_x\\s*\\({1}(.*?,){3}";
      while (regex_search(search_str, fn_match, fn_regex)) {
        search_str = fn_match.suffix();
        if (regex_search(search_str, val_match, val_regex)) {
          if (std::stof(val_match[0]) != _width.getUniformValue()) {
            return true;
          }
        }
      }
      // rect bin y
      search_str = sql_str;
      fn_regex = "rect_pixel_bin_y\\s*\\({1}(.*?,){3}";
      while (regex_search(search_str, fn_match, fn_regex)) {
        search_str = fn_match.suffix();
        if (regex_search(search_str, val_match, val_regex)) {
          if (std::stof(val_match[0]) != _height.getUniformValue()) {
            return true;
          }
        }
      }
      // Doing a standard uni-variate pixel bin query so use GL_MAX blending
      return false;
    }
  }
  return true;
}

void SymbolMark_Proc::_updateShader() {
  if (!_shaderDirty || !_perGpuData.size() || _isEmpty || !_ctx.isReadyForRender(*this)) {
    // early out
    return;
  }

  auto& shader_mgr = _ctx.getShaderManager();

  auto builders = vector_from_initializer_list<ShaderBuilderUqPtr>(
      {shader_mgr.createBuilder("Marks/fastSymbolTemplate.vert", ShaderStage::kVertex),
       shader_mgr.createBuilder("Marks/fastSymbolTemplate.frag",
                                ShaderStage::kFragment)});

  builders[0]->replaceFirstTag("computeX",
                               std::to_string(static_cast<int>(_posDimTypes.xType)));
  builders[0]->replaceFirstTag("computeY",
                               std::to_string(static_cast<int>(_posDimTypes.yType)));
  builders[0]->replaceFirstTag("computeWidth",
                               std::to_string(static_cast<int>(_posDimTypes.widthType)));
  builders[0]->replaceFirstTag("computeHeight",
                               std::to_string(static_cast<int>(_posDimTypes.heightType)));

  BaseMark::_setKeyInShaderBuilder(*builders[0]);

  for (auto prop : _propBufLocState.vboProps) {
    const auto& scaleRefPtr = prop->getScaleReference();
    if (scaleRefPtr != nullptr) {
      scaleRefPtr->buildSubroutineBindings(*builders[0], "_" + prop->getName());
      scaleRefPtr->buildSubroutineBindings(*builders[1], "_" + prop->getName());
    }
  }

  for (auto prop : _propBufLocState.uniformProps) {
    const auto& scaleRefPtr = prop->getScaleReference();
    if (scaleRefPtr != nullptr) {
      scaleRefPtr->buildSubroutineBindings(*builders[0], "_" + prop->getName());
      scaleRefPtr->buildSubroutineBindings(*builders[1], "_" + prop->getName());
    }
  }

  BaseMark::_insertPropertyCodeInShaderBuilders(
      builders,
      _usedPropsConst,
      MarkProjectionShaderPolicy({&_x, &_x2, &_xc, &_y, &_y2, &_yc}));

  BaseMark::_setColorConvertSubroutines(*builders[0], _fillColor);
  BaseMark::_setColorConvertSubroutines(*builders[0], _strokeColor);

  // TODO(scb): add special handlers for stroke width < 1.0 which needs slightly
  // different antialiasing (stroke never fully covers pixel)
  bool do_fill = _doFill();
  bool do_stroke = _doStroke();

  if (do_fill && do_stroke) {
    builders[1]->addSubroutineBinding(
        "mapDistanceToColor", "mapDistanceToColorBoth", true);
  } else if (do_fill) {
    builders[1]->addSubroutineBinding(
        "mapDistanceToColor", "mapDistanceToColorFill", true);
  } else {
    builders[1]->addSubroutineBinding(
        "mapDistanceToColor", "mapDistanceToColorStroke", true);
  }

#ifndef HAVE_SPIRV
  auto vert_shader = shader_mgr.buildGlsl(*builders[0]);
  auto frag_shader = shader_mgr.buildGlsl(*builders[1]);

  ::GfxDriver::SubroutineMap merged_map = shader_mgr.mergeSubroutineMaps(builders);
#else
  std::array<GfxDriver::spirv_t, 2> spirv;
  spirv[0] = shader_mgr.buildSpirv(*builders[0]);
  spirv[1] = shader_mgr.buildSpirv(*builders[1]);
#endif

  ::GfxDriver::DeviceContext::ContextGuard ctx_guard(nullptr, false);
  for (auto& itr : _perGpuData) {
    auto& qrmGpuData = itr.second.getRootPerGpuData();
    ctx_guard.activate(&qrmGpuData.getDeviceContext());
#ifndef HAVE_SPIRV
    itr.second.shaderPtr =
        qrmGpuData.getResourceManager().createShader(vert_shader, frag_shader);
    itr.second.shaderPtr->setSubroutines(merged_map);
#else
    itr.second.shaderPtr = qrmGpuData.getResourceManager().createShader(
        spirv[0], spirv[1], GfxDriver::spirv_t());
#endif
  }

  _shaderDirty = false;

  // set the props dirty to force a rebind with the new shader
  setPropsDirty();
}

void SymbolMark_Proc::_buildFillVAO(PerGpuData& gpuData) {
  int cnt = 0;
  int vboSize = 0;
  int itrSize = 0;
  auto gpuId = gpuData.getGpuId();

  VboLayoutAttrToShaderAttrMap attrMap;
  for (auto& itr : _propBufLocState.vboProps) {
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
                            ": Invalid symbol mark. The sizes of the vertex buffer "
                            "attributes do not match for gpuId " +
                            std::to_string(gpuId) + ". " + std::to_string(vboSize) +
                            "!=" + std::to_string(itrSize));
    }

    itr->addToVboAttrMap(gpuId, attrMap);
  }

  gpuData.vaoPtr = gpuData.getResourceManager().createVertexArray(attrMap);
}

void SymbolMark_Proc::_bindUniformProperties(GLShader* activeShader) {
  BaseMark::_bindKeyPropUniformAttributes(activeShader);

  for (auto prop : _propBufLocState.vboProps) {
    const auto& scaleRefPtr = prop->getScaleReference();
    if (scaleRefPtr != nullptr) {
      scaleRefPtr->bindUniforms(*activeShader, "_" + prop->getName());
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
    prop->bindUniformScaleToRenderer(activeShader);
  }

  BaseMark::_bindIDPropUniformAttributes(activeShader);
  BaseMark::_bindUniformProperties(activeShader);

  float pivotx = (_posDimTypes.xType == CoordinateType::CENTER ? 0.0f : 0.5f);
  float pivoty = (_posDimTypes.yType == CoordinateType::CENTER ? 0.0f : 0.5f);

  activeShader->setUniformAttribute("uViewProjMatrix",
                                    _ctx.getViewProjMatrix().getDataArrayRef());
  activeShader->setUniformAttribute("uPivotx", pivotx);
  activeShader->setUniformAttribute("uPivoty", pivoty);

  activeShader->bindSubroutines();  // Non-spirv only
}

void SymbolMark_Proc::_updateRenderPropertyGpuResources(
    const QueryRendererContext& ctx,
    const std::set<GpuId>& usedGpus,
    const std::set<GpuId>& unusedGpus) {
  for (auto prop : _usedProps) {
    prop->initGpuResources(ctx, usedGpus, unusedGpus);
  }
}

bool SymbolMark_Proc::draw(OpenGLContext* glContext, const GpuId& gpuId) {
  // NOTE: shader should have been updated before calling this
  auto itr = _perGpuData.find(gpuId);
  if (itr == _perGpuData.end() || _isEmpty) {
    return false;
  }

  auto& qrmGpuData = itr->second.getRootPerGpuData();
  CHECK(&qrmGpuData.getDeviceContext() == glContext);

#if GLRENDERER_PROFILE_MODE == GLRENDERER_PROFILE_CPU_AND_GPU
  GfxDriver::GL::GLTimerQuery gltimer;
  gltimer.start();
#endif

  glContext->bindShader(itr->second.shaderPtr);
  glContext->bindVertexArray(itr->second.vaoPtr);

  if (hasProjection()) {
    ShaderUtils::bindViewportToShader(
        glContext, itr->second.shaderPtr, ShaderUtils::ViewportBindMode::HeightWidth);
  }

  _bindUniformProperties(itr->second.shaderPtr.get());

  // TODO(scb): this is a fix for visible symbol boundaries when rendering
  // binned queries (for heatmaps). We switch to using GL_MAX for the blend
  // equation, which prevents the alpha channel from becoming too opaque and the
  // color channel from becoming too bright on the edges of symbols. This is
  // actually only a problem when the symbol is not 100% opaque OR if stroke is
  // being used and not accounted for by the query parameters (stroke grows the
  // symbol beyond its width and height by a factor of strokeWidth*0.5)

  // NOTES:
  // 1/ In the case of bi- or multi-variate queries, where symbol size is also driven
  // by a data field, we need to use standard compositing, since visible overlap of the
  // symbols is expected, and should be captured properly. We also need to check if
  // width and height are constant values, but greater than the step factor specified
  // in the original query. This latter case would be very odd, but is also a case
  // where symbol overlap is expected.
  // 2/ TODO(scb): Having rendering method vary based on query type/parameters is quite
  // reasonable, but this feels very ad hoc. We should define a more explicit API
  // for this going forward.
  bool do_std_blend = _doStandardBlend();
  const auto currBlendEqRGB = glContext->getAttr<GLenum>(GL_BLEND_EQUATION_RGB);
  const auto currBlendEqAlpha = glContext->getAttr<GLenum>(GL_BLEND_EQUATION_ALPHA);
  ScopeGuard const blendScopeGuard =
      [glContext, do_std_blend, currBlendEqRGB, currBlendEqAlpha] {
        glContext->disable(GL_PROGRAM_POINT_SIZE);
        if (!do_std_blend) {
          glContext->setBlendEquationSeparate(currBlendEqRGB, currBlendEqAlpha);
        }
      };

  if (!do_std_blend) {
    glContext->setBlendEquation(GL_MAX);
  }
  glContext->enable(GL_PROGRAM_POINT_SIZE);

  MAPD_CHECK_GL_ERROR(glPointParameteri(GL_POINT_SPRITE_COORD_ORIGIN, GL_LOWER_LEFT));
  glContext->drawVertexBuffers(GL_POINTS, 0, itr->second.vaoPtr->numVertices());

#if GLRENDERER_PROFILE_MODE == GLRENDERER_PROFILE_CPU_AND_GPU
  gltimer.end();
  float elapsed = gltimer.getElapsed();
  std::cout << "SymbolMark_Proc::draw[gpuId:" << gpuId << "] Time: " << elapsed << " ms"
            << std::endl;
#endif

  return true;
}

std::vector<BaseMark::CoordAttrInfo2d> SymbolMark_Proc::getCoordProps() const {
  std::vector<CoordAttrInfo2d> rtn;
  rtn.emplace_back(getPropFromCoordType(_posDimTypes.xType, _x, _x2, _xc),
                   getPropFromCoordType(_posDimTypes.yType, _y, _y2, _yc));

  if (_posDimTypes.widthType == DimensionType::COORDS ||
      _posDimTypes.heightType == DimensionType::COORDS) {
    rtn.emplace_back(&_x2, &_y2);
  }

  return rtn;
}

SymbolMark_Proc::operator std::string() const {
  return "SymbolMark_Proc " + std::string(_ctx.getRenderSession());
}

}  // namespace QueryRenderer
