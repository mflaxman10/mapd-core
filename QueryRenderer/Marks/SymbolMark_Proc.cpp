#include "SymbolMark_Proc.h"
#include <GfxDriver/Drivers/GL/GLProfiler.h>
#include <GfxDriver/Drivers/GL/GLResourceManager.h>
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/ShaderCompiler/Library.h>
#include <Shared/scope.h>
#include <boost/algorithm/string/find.hpp>
#include <regex>
#include "../Projections/Projection.h"
#include "../Utils/ShaderUtils.h"
#include "MarkProjectionShaderPolicy.h"

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::GL::GLShader;
using ::GfxDriver::GL::OpenGLContext;
using ::GfxDriver::GL::VboLayoutAttrToShaderAttrMap;
using rapidjson::Value;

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

  if (!xJsonPath.GetTokenCount()) {
    if (x2JsonPath.GetTokenCount()) {
      x = SymbolMark_Proc::CoordinateType::SECONDARY;
    } else if (xcJsonPath.GetTokenCount()) {
      x = SymbolMark_Proc::CoordinateType::CENTER;
    }
  } else if (x2JsonPath.GetTokenCount()) {
    width = SymbolMark_Proc::DimensionType::COORDS;
  }

  if (!yJsonPath.GetTokenCount()) {
    if (y2JsonPath.GetTokenCount()) {
      y = SymbolMark_Proc::CoordinateType::SECONDARY;
    } else if (ycJsonPath.GetTokenCount()) {
      y = SymbolMark_Proc::CoordinateType::CENTER;
    }
  } else if (y2JsonPath.GetTokenCount()) {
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

SymbolMark_Proc::SymbolMark_Proc(const Value& obj,
                                 const rapidjson::Pointer& objPath,
                                 const QueryRendererContextShPtr& ctx)
    : BaseMark(GeomType::SYMBOLS,
               ctx,
               obj,
               objPath,
               QueryDataTableBaseType::BASIC_VBO,
               false)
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

  if (_ctx->doHitTest()) {
    _usedProps.insert(&_id);
  }
  _usedPropsConst.insert(_usedProps.cbegin(), _usedProps.cend());

  _initPropertiesFromJSONObj(obj, objPath, true, true);
  _initTransformsFromJSONObj(obj, objPath, getCoordProps());
  _initGpuResources(_ctx.get(), true);
  _jsonPath = objPath;
  _updateShader();
}

SymbolMark_Proc::~SymbolMark_Proc() {}

BaseRenderPropertyConstSet SymbolMark_Proc::_getUsedProps() const {
  return _usedPropsConst;
}

void SymbolMark_Proc::_initPropertiesFromJSONObj(const rapidjson::Value& obj,
                                                 const rapidjson::Pointer& objPath,
                                                 const bool dataChanged,
                                                 const bool init) {
  // TODO(croot): move "properties" to a static const somewhere
  std::string propertiesProp = "properties";

  Value::ConstMemberIterator mitr;

  RUNTIME_EX_ASSERT((mitr = obj.FindMember(propertiesProp.c_str())) != obj.MemberEnd(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getRenderSession(),
                        obj,
                        "mark objects must have a \"properties\" property."));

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

    initPropFunc(propObj,
                 &_shape,
                 [this](const std::string& propName, const Value& jsonval) {
                   RUNTIME_EX_ASSERT(jsonval.IsObject() || jsonval.IsInt() ||
                                         jsonval.IsUint64() || jsonval.IsString(),
                                     RapidJSONUtils::getJsonParseErrorStr(
                                         _ctx->getRenderSession(),
                                         jsonval,
                                         "\"" + propName +
                                             "\" symbol mark property must be a "
                                             "scale/data references or an enum "
                                             "value (i.e. an int or a string)"));
                 },
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) {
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
        propObj,
        &_x,
        objNumCheck,
        [&](const Value&) {
          initPropFunc(propObj, &_x2, objNumCheck, nullptr, nullptr, nullptr, nullptr);
          _xc.clear();
        },
        nullptr,
        nullptr,
        [&](const Value&) {
          initPropFunc(propObj,
                       &_x2,
                       objNumCheck,
                       [&](const Value&) { _xc.clear(); },
                       nullptr,
                       nullptr,
                       [&](const Value&) {
                         initPropFunc(
                             propObj,
                             &_xc,
                             objNumCheck,
                             nullptr,
                             nullptr,
                             nullptr,
                             [this, &propObj](const Value&) {
                               THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
                                   _ctx->getRenderSession(),
                                   propObj,
                                   "An \"" + _x.getName() + "\", \"" + _x2.getName() +
                                       "\", or \"" + _xc.getName() +
                                       "\" mark property must exist for symbol marks."));
                             });
                       });
        });

    initPropFunc(
        propObj,
        &_y,
        objNumCheck,
        [&](const Value&) {
          initPropFunc(propObj, &_y2, objNumCheck, nullptr, nullptr, nullptr, nullptr);
          _yc.clear();
        },
        nullptr,
        nullptr,
        [&](const Value&) {
          initPropFunc(propObj,
                       &_y2,
                       objNumCheck,
                       [&](const Value&) { _yc.clear(); },
                       nullptr,
                       nullptr,
                       [&](const Value&) {
                         initPropFunc(
                             propObj,
                             &_yc,
                             objNumCheck,
                             nullptr,
                             nullptr,
                             nullptr,
                             [this, &propObj](const Value&) {
                               THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
                                   _ctx->getRenderSession(),
                                   propObj,
                                   "An \"" + _y.getName() + "\", \"" + _y2.getName() +
                                       "\", or \"" + _yc.getName() +
                                       "\" mark property must exist for symbol marks."));
                             });
                       });
        });

    if (!_x.getJsonPath().GetTokenCount() || !_x2.getJsonPath().GetTokenCount()) {
      initPropFunc(
          propObj,
          &_width,
          objNumCheck,
          nullptr,
          nullptr,
          nullptr,
          [this, &propObj](const Value&) {
            THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
                _ctx->getRenderSession(),
                propObj,
                "A \"" + _width.getName() +
                    "\" mark property must exist for symbol marks if either the \"" +
                    _x.getName() + "\" or \"" + _x2.getName() + "\" aren't defined."));
          });
    } else {
      _width.clear();
    }

    if (!_y.getJsonPath().GetTokenCount() || !_y2.getJsonPath().GetTokenCount()) {
      initPropFunc(
          propObj,
          &_height,
          objNumCheck,
          nullptr,
          nullptr,
          nullptr,
          [this, &propObj](const Value&) {
            THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
                _ctx->getRenderSession(),
                propObj,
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

    initPropFunc(propObj,
                 &_fillColor,
                 objColorCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) {
                   _fillColor.initializeValue(
                       ::GfxDriver::Colors::ColorUnion(0.0f, 0.0f, 0.0f, 1.0f));
                 });

    initPropFunc(
        propObj, &_opacity, objNumCheck, nullptr, nullptr, nullptr, [this](const Value&) {
          _opacity.initializeValue(1.0f);
        });

    initPropFunc(propObj,
                 &_fillOpacity,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) { _fillOpacity.initializeValue(1.0f); });

    // validate the opacities with accumulation rendering
    // opacity/fillOpacity must be a uniform set to 1.0 if accumulation
    // is activated on the fillColor
    // TODO(croot): use opacity as a weight when accumulating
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
                 &_strokeColor,
                 objColorCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) {
                   _strokeColor.initializeValue(
                       ::GfxDriver::Colors::ColorUnion(1.0f, 1.0f, 1.0f, 1.0f));
                 });

    initPropFunc(propObj,
                 &_strokeWidth,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) { _strokeWidth.initializeValue(0); });

    initPropFunc(propObj,
                 &_strokeOpacity,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) { _strokeOpacity.initializeValue(1.0f); });

    if (_doStroke() != preDoStroke) {
      setShaderDirty();
    }

    BaseMark::initIdPropertyFromJSONObj(*this, _id, dataChanged, propObj);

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

void SymbolMark_Proc::_buildShaderStrings(std::vector<std::string>& shaderSrcs) {
  auto builder = _ctx->getShaderBuilder();

  boost::replace_first(
      shaderSrcs[0], "<computeX>", std::to_string(static_cast<int>(_posDimTypes.xType)));
  boost::replace_first(
      shaderSrcs[0], "<computeY>", std::to_string(static_cast<int>(_posDimTypes.yType)));
  boost::replace_first(shaderSrcs[0],
                       "<computeWidth>",
                       std::to_string(static_cast<int>(_posDimTypes.widthType)));
  boost::replace_first(shaderSrcs[0],
                       "<computeHeight>",
                       std::to_string(static_cast<int>(_posDimTypes.heightType)));

  BaseMark::_setKeyInShaderSrc(shaderSrcs[0]);

  // Inject scale code as needed and handle projections
  BaseMark::_insertPropertyCodeInShaderSrcs(
      shaderSrcs,
      _usedPropsConst,
      MarkProjectionShaderPolicy({&_x, &_x2, &_xc, &_y, &_y2, &_yc}));
}

void SymbolMark_Proc::_updateShader() {
  if (!_shaderDirty || !_perGpuData.size() || _isEmpty ||
      !_ctx->isReadyForRender(*this)) {
    // early out
    return;
  }

  auto builder = _ctx->getShaderBuilder();

#ifdef HAVE_SPIRV
  builder->pushSpirv();
#endif

  std::vector<std::string> shaderSrcs = {
      builder->getTemplate("Marks/fastSymbolTemplate.vert"),
      builder->getTemplate("Marks/fastSymbolTemplate.frag")};

  _buildShaderStrings(shaderSrcs);

#ifdef HAVE_SPIRV
  std::array<::GfxDriver::ShaderCompiler::Spirv, 2> spirv;
  builder->generateSpirv(
      shaderSrcs[0], ::GfxDriver::ShaderStage::Vertex, &spirv[0], true, false, true);
  builder->generateSpirv(
      shaderSrcs[1], ::GfxDriver::ShaderStage::Fragment, &spirv[1], true, false, true);

  builder->popSpirv();
#endif

  ::GfxDriver::DeviceContext::ContextGuard ctx_guard(nullptr, false);
  RootPerGpuDataShPtr qrmGpuData;
  for (auto& itr : _perGpuData) {
    qrmGpuData = itr.second.getRootPerGpuData();
    auto currGLContext = dynamic_cast<OpenGLContext*>(qrmGpuData->deviceContextPtr.get());
    ctx_guard.activate(currGLContext);

#ifdef HAVE_SPIRV
    itr.second.shaderPtr = qrmGpuData->getResourceManager().createShader(
        spirv[0], spirv[1], ::GfxDriver::ShaderCompiler::Spirv());
#else
    itr.second.shaderPtr = qrmGpuData->getResourceManager().createShader(
        builder->addExtensionAndPreprocessorInfo(shaderSrcs[0]),
        builder->addExtensionAndPreprocessorInfo(shaderSrcs[1]));
#endif

    // TODO(croot): for marks requiring ssbos,
    // should check the shader block layout attached
    // to the ssbo with that in the shader when the GLShader
    // is fixed to parse the shader code to add interface block
    // attrs in the order they're defined in the shader because there
    // doesn't seem to be an opengl api to get those in order.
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
  for (auto& itr : _vboProps) {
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

  GLShader::SubroutineMap subroutines;
  for (auto prop : _vboProps) {
    const ScaleRefShPtr& scalePtr = prop->getScaleReference();
    if (scalePtr != nullptr) {
      scalePtr->bindUniformsToRenderer(activeShader, subroutines, "_" + prop->getName());
    }
  }

  for (auto prop : _uniformProps) {
    const ScaleRefShPtr& scalePtr = prop->getScaleReference();
    if (scalePtr != nullptr) {
      scalePtr->bindUniformsToRenderer(activeShader, subroutines, "_" + prop->getName());
    }

    if (activeShader->hasUniformAttribute(prop->getName())) {
      prop->bindUniformToRenderer(activeShader, prop->getName());
    }
  }

  for (auto prop : _decimalProps) {
    prop->bindUniformScaleToRenderer(activeShader);
  }

  BaseMark::_bindIDPropUniformAttributes(activeShader);
  BaseMark::_bindUniformProperties(activeShader);

#ifndef HAVE_SPIRV
  BaseMark::_setColorConvertSubroutines(activeShader, _fillColor, subroutines);
  BaseMark::_setColorConvertSubroutines(activeShader, _strokeColor, subroutines);

  // TODO(scb): add special handlers for stroke width < 1.0 which needs slightly
  // different antialiasing (stroke never fully covers pixel)
  bool do_fill = _doFill();
  bool do_stroke = _doStroke();

  if (do_fill && do_stroke) {
    subroutines["mapDistanceToColor"] = "mapDistanceToColorBoth";
  } else if (do_fill) {
    subroutines["mapDistanceToColor"] = "mapDistanceToColorFill";
  } else {
    subroutines["mapDistanceToColor"] = "mapDistanceToColorStroke";
  }

  if (subroutines.size()) {
    activeShader->setSubroutines(subroutines);
  }
#endif

  float pivotx = (_posDimTypes.xType == CoordinateType::CENTER ? 0.0f : 0.5f);
  float pivoty = (_posDimTypes.yType == CoordinateType::CENTER ? 0.0f : 0.5f);

  activeShader->setUniformAttribute("uViewProjMatrix",
                                    _ctx->getViewProjMatrix().getDataArrayRef());
  activeShader->setUniformAttribute("uPivotx", pivotx);
  activeShader->setUniformAttribute("uPivoty", pivoty);
}

void SymbolMark_Proc::_updateRenderPropertyGpuResources(
    const QueryRendererContext* ctx,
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

  RootPerGpuDataShPtr qrmGpuData = itr->second.getRootPerGpuData();
  CHECK(qrmGpuData);

  ::GfxDriver::DeviceContext* dvc = qrmGpuData->deviceContextPtr.get();
  CHECK(dvc == glContext);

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
  return "SymbolMark_Proc " + std::string(_ctx->getRenderSession());
}

}  // namespace QueryRenderer
