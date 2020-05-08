#include "QueryRenderer/Marks/SymbolMark_Proc.h"

#include <iterator>
#include <regex>

#include <glbinding/gl/functions.h>
#include <boost/algorithm/string/find.hpp>

#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/GLProfiler.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Marks/MarkProjectionShaderPolicy.h"
#include "QueryRenderer/Marks/Utils.h"
#include "QueryRenderer/Projections/Projection.h"
#include "Shared/scope.h"

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::ShaderManager;
using ::GfxDriver::ShaderStage;
using ::GfxDriver::VboLayoutAttrToShaderAttrMap;
using ::GfxDriver::GL::OpenGLContext;
using ShaderBuilder = ::GfxDriver::ShaderManager::Builder;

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
    , _x2(this, "x2", ctx)
    , _xc(this, "xc", ctx)
    , _y2(this, "y2", ctx)
    , _yc(this, "yc", ctx)
    , _width(this, "width", ctx)
    , _height(this, "height", ctx)
    , _angle(this, "angle", ctx)
    , _angleUnit(this,
                 "angleUnit",
                 QueryDataType::ANGLE_UNIT_ENUM,
                 ctx,
                 false,
                 true,
                 false,
                 convertStringToAngleUnitEnum)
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
    const auto initPropFunc = [&](const JSONLocation& prop_loc,
                                  BaseRenderProperty* prop,
                                  ValidateFunc validateTypeFunc = nullptr,
                                  JSONParseCBFunc postUpdateFunc = nullptr,
                                  JSONParseCBFunc postDataUpdateFunc = nullptr,
                                  JSONParseCBFunc postUpToDateFunc = nullptr,
                                  JSONParseCBFunc postEmptyFunc =
                                      nullptr) -> JSONLocation {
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

    const auto preIsStaticShape = isEnumExplicitlyDefined(_shape);
    auto preShape = static_cast<int>(SymbolShapeType::CIRCLE);
    if (preIsStaticShape) {
      preShape = _shape.getUniformValue();
    }

    initPropFunc(
        prop_loc,
        &_shape,
        [](const std::string& propName, const JSONLocation& shape_loc) {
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
          initPropFunc(
              prop_loc,
              &_x2,
              objNumCheck,
              [&](const JSONLocation&) { _xc.clear(); },
              nullptr,
              nullptr,
              [&](const JSONLocation&) {
                initPropFunc(prop_loc,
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
          initPropFunc(
              prop_loc,
              &_y2,
              objNumCheck,
              [&](const JSONLocation&) { _yc.clear(); },
              nullptr,
              nullptr,
              [&](const JSONLocation&) {
                initPropFunc(prop_loc,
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

    bool prevIsAngleEnabled = _doAngle();
    initPropFunc(prop_loc,
                 &_angle,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const JSONLocation&) { _angle.initializeValue(0.0f); });

    bool doAngle = _doAngle();
    if (doAngle != prevIsAngleEnabled) {
      setShaderDirty();
    }

    if (doAngle) {
      initPropFunc(prop_loc,
                   &_angleUnit,
                   objEnumCheck,
                   nullptr,
                   nullptr,
                   nullptr,
                   [this](const JSONLocation&) {
                     _angleUnit.initializeValue(static_cast<int>(AngleUnit::kDegrees));
                   });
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

    const bool prevIsFillEnabled = _doFill();
    const bool prevIsStrokeEnabled = _doStroke();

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

    const auto isFillEnabled = _doFill();
    if (isFillEnabled != prevIsFillEnabled ||
        (isFillEnabled && _fillColor.getColorType() != prevFillColorType)) {
      setShaderDirty();
    }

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

    const auto isStrokeEnabled = _doStroke();
    if (isStrokeEnabled != prevIsStrokeEnabled ||
        (isStrokeEnabled && _strokeColor.getColorType() != prevStrokeColorType)) {
      setShaderDirty();
    }

    _initIds(dataChanged);

    BaseRenderPropertySet used_props = {&_shape,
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
    if (doAngle) {
      used_props.insert(&_angle);
      used_props.insert(&_angleUnit);
    }

    bool used_props_changed = _usedProps != used_props;
    if (used_props_changed) {
      _usedProps = std::move(used_props);
      _usedPropsConst.clear();
      _usedPropsConst.insert(_usedProps.cbegin(), _usedProps.cend());
    }

    if (init || dataChanged || used_props_changed) {
      _propBufLocState.clear();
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

bool SymbolMark_Proc::_doAngle() {
  return (_angle.isDataDriven() || _angle.getUniformValue() != 0);
}

bool SymbolMark_Proc::_doStandardBlend() {
  if (_width.isDataDriven() || _height.isDataDriven()) {
    return true;
  }
  auto sqlDataPtr = std::dynamic_pointer_cast<BaseQueryDataTableSQL>(_dataPtr);
  if (sqlDataPtr) {
    std::string sql_str = sqlDataPtr->getSqlQueryStr();
    // check if we're doing any type of pixel bin query
    std::regex pixel_bin_regex(
        "(?:rect_|reg_hex_(?:horiz_|vert_))?pixel_bin(?:_x|_y|_packed)?");
    if (std::regex_search(sql_str, pixel_bin_regex)) {
      // verify that width in query matches mark width
      std::regex val_regex("(?:\\d|\\.)+");
      std::smatch fn_match;
      std::smatch val_match;
      std::string search_str = sql_str;
      // hex bin (any)
      std::regex fn_regex(
          "reg_hex_(?:horiz_|vert_)pixel_bin(?:_x|_y|_packed)\\s*\\({1}(.*?,){6}");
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
      // rect bin packed
      search_str = sql_str;
      fn_regex = "rect_pixel_bin_packed\\s*\\({1}(.*?,){6}";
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
  auto do_angle = _doAngle();
  ShaderManager::BuilderShPtrVector builders;
  if (do_angle) {
    builders = shader_mgr.createBuilderVector({{"Marks/fastSymbolTemplate_passthru.vert"},
                                               {"Marks/fastSymbolTemplate.frag"},
                                               {"Marks/fastSymbolTemplate.geom"}});
  } else {
    builders = shader_mgr.createBuilderVector(
        {{"Marks/fastSymbolTemplate.vert"}, {"Marks/fastSymbolTemplate.frag"}});
  }

  builders[0]->replaceFirstTag("computeX",
                               std::to_string(static_cast<int>(_posDimTypes.xType)));
  builders[0]->replaceFirstTag("computeY",
                               std::to_string(static_cast<int>(_posDimTypes.yType)));
  builders[0]->replaceFirstTag("computeWidth",
                               std::to_string(static_cast<int>(_posDimTypes.widthType)));
  builders[0]->replaceFirstTag("computeHeight",
                               std::to_string(static_cast<int>(_posDimTypes.heightType)));

  BaseMark::_setKeyInShaderBuilder(*builders[0]);

  // Fragment shader needs to switch out fUV for gl_PointCoord when using geometry
  // shader billboards
  builders[1]->replaceFirstTag("usingGeomShader", std::to_string(do_angle));

  // Insert accumIdx passthrough in the geometry shader for accumulation support
  if (do_angle) {
    builders[2]->replaceFirstTag("doAccumIndex",
                                 std::to_string(_fillColor.hasAccumulator()));
  }

  for (auto prop : _propBufLocState.vboProps) {
    const auto& scaleRefPtr = prop->getScaleReference();
    if (scaleRefPtr != nullptr) {
      scaleRefPtr->buildSubroutineBindings(*builders[0], "_" + prop->getName());
      scaleRefPtr->buildSubroutineBindings(*builders[1], "_" + prop->getName());
      if (do_angle) {
        scaleRefPtr->buildSubroutineBindings(*builders[2], "_" + prop->getName());
      }
    }
  }

  for (auto prop : _propBufLocState.uniformProps) {
    const auto& scaleRefPtr = prop->getScaleReference();
    if (scaleRefPtr != nullptr) {
      scaleRefPtr->buildSubroutineBindings(*builders[0], "_" + prop->getName());
      scaleRefPtr->buildSubroutineBindings(*builders[1], "_" + prop->getName());
      if (do_angle) {
        scaleRefPtr->buildSubroutineBindings(*builders[2], "_" + prop->getName());
      }
    }
  }

  BaseMark::_insertPropertyCodeInShaderBuilders(
      builders,
      _usedPropsConst,
      MarkProjectionShaderPolicy({&_x, &_x2, &_xc, &_y, &_y2, &_yc}));

  // color props in either vertex or geometry shader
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

  _ctx.clearMarkShaders(*this);
  _ctx.buildMarkShaders(*this, MarkGpuResourceSlot::kFill, "SymbolMark Fill", builders);
  _shaderDirty = false;

  // set the props dirty to force a rebind with the new shader
  setPropsDirty();
}

void SymbolMark_Proc::_buildFillPrimitiveAssemblies(PerGpuData& gpuData) {
  int cnt = 0;
  int vboSize = 0;
  int itrSize = 0;
  auto gpuId = gpuData.getGpuId();
  CHECK(!gpuData.fillMaterials.empty());

  VboLayoutAttrToShaderAttrMap attrMap;
  for (auto& itr : _propBufLocState.vboProps) {
    if (!gpuData.fillMaterials[0]->hasVertexAttribute(itr->getName())) {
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

  gpuData.fillPrimitiveAssemblies.clear();
  gpuData.fillPrimitiveAssemblies.push_back(
      gpuData.getResourceManager().createPrimitiveAssembly(
          "SymbolMark_Proc", *gpuData.fillMaterials[0], attrMap));
}

void SymbolMark_Proc::_bindUniformProperties(const GfxDriver::DeviceContext& device_ctx,
                                             GfxDriver::Material& activeMaterial,
                                             uint32_t viewport_width,
                                             uint32_t viewport_height) {
  BaseMark::_bindKeyPropUniformAttributes(activeMaterial);

  if (hasProjection()) {
    activeMaterial.setViewportAttributes(0, 0, _ctx.getWidth(), _ctx.getHeight());
  }

  for (auto prop : _propBufLocState.vboProps) {
    const auto& scaleRefPtr = prop->getScaleReference();
    if (scaleRefPtr != nullptr) {
      scaleRefPtr->bindUniforms(activeMaterial, "_" + prop->getName());
    }
  }

  for (auto prop : _propBufLocState.uniformProps) {
    const auto& scaleRefPtr = prop->getScaleReference();
    if (scaleRefPtr != nullptr) {
      scaleRefPtr->bindUniforms(activeMaterial, "_" + prop->getName());
    }

    prop->bindUniformToRenderer(activeMaterial, prop->getName());
  }

  for (auto prop : _propBufLocState.decimalProps) {
    prop->bindUniformScaleToRenderer(activeMaterial);
  }

  BaseMark::_bindIDPropUniformAttributes(activeMaterial);
  BaseMark::_bindUniformProperties(activeMaterial);

  float pivotx = (_posDimTypes.xType == CoordinateType::CENTER ? 0.0f : 0.5f);
  float pivoty = (_posDimTypes.yType == CoordinateType::CENTER ? 0.0f : 0.5f);

  activeMaterial.setUniformAttribute("uVPmatrix",
                                     _ctx.getViewProjMatrix().getDataArrayRef());
  activeMaterial.setUniformAttribute("uPivotx", pivotx);
  activeMaterial.setUniformAttribute("uPivoty", pivoty);

  if (_doAngle()) {
    activeMaterial.setUniformAttribute("uInvWidth", 1.0f / (float)viewport_width);
    activeMaterial.setUniformAttribute("uInvHeight", 1.0f / (float)viewport_height);
    if (!_angle.isDataDriven()) {
      float angle = -_angle.getUniformValue();
      if (_angleUnit.getUniformValue() == static_cast<int>(AngleUnit::kDegrees)) {
        angle = angle * 3.14159265359f / 180.0f;
      }
      activeMaterial.setUniformAttribute("uSinAngle", std::sin(angle));
      activeMaterial.setUniformAttribute("uCosAngle", std::cos(angle));
    }
  }
}

void SymbolMark_Proc::_updateRenderPropertyGpuResources(
    const QueryRendererContext& ctx,
    const std::set<GpuId>& usedGpus,
    const std::set<GpuId>& unusedGpus) {
  for (auto prop : _usedProps) {
    prop->initGpuResources(ctx, usedGpus, unusedGpus);
  }
}

bool SymbolMark_Proc::draw(const GfxDriver::DeviceContext& deviceContext,
                           const PerGpuData& markGpuData) {
  // NOTE: shader should have been updated before calling this
#if GLRENDERER_PROFILE_MODE == GLRENDERER_PROFILE_CPU_AND_GPU
  GfxDriver::GL::GLTimerQuery gltimer;
  gltimer.start();
#endif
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

  if (!_doStandardBlend()) {
    pipeline_descriptor->setBlendEquation(gfx::BlendEquation::kMax);
  }

  if (!_doAngle()) {
    pipeline_descriptor->setEnableProgramPointSize(true);
  }

  pipeline_descriptor->setPointSpriteCoordOrigin(gfx::PointSpriteCoordOrigin::kLowerLeft);

  // END OF PIPELINE INIT
  //
  ///////////////////////////////////////////////////////////////////////////////

  ScopeGuard const restore_state = [&] {
    pipeline_descriptor->setToDefault();
    gl_context->activatePipelineDescriptor(*pipeline_descriptor);
  };

  _bindUniformProperties(
      deviceContext, *markGpuData.fillMaterials[0], _ctx.getWidth(), _ctx.getHeight());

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

  pipeline_descriptor->setPrimitiveAssembly(markGpuData.fillPrimitiveAssemblies[0].get());
  pipeline_descriptor->setMaterial(markGpuData.fillMaterials[0].get());

  gl_context->activatePipelineDescriptor(*pipeline_descriptor);

  gl_context->drawVertexBuffers(
      GL_POINTS, 0, markGpuData.fillPrimitiveAssemblies[0]->numVertices());

#if GLRENDERER_PROFILE_MODE == GLRENDERER_PROFILE_CPU_AND_GPU
  gltimer.end();
  float elapsed = gltimer.getElapsed();
  std::cout << "SymbolMark_Proc::draw[gpuId:" << deviceContext.getGpuId()
            << "] Time: " << elapsed << " ms" << std::endl;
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
