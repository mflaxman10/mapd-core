#include "SymbolMark.h"
#include "../Projections/Projection.h"
#include "../Utils/ShaderUtils.h"
#include "MarkProjectionShaderPolicy.h"
#include "Utils.h"

#include <GfxDriver/Drivers/GL/GLProfiler.h>
#include <GfxDriver/Drivers/GL/GLResourceManager.h>
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/ShaderCompiler/ShaderManager.h>
#include <Shared/scope.h>
#include <boost/algorithm/string/find.hpp>

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::GL::GLInterleavedBufferLayout;
using ::GfxDriver::GL::GLInterleavedBufferLayoutShPtr;
using ::GfxDriver::GL::GLShader;
using ::GfxDriver::GL::GLVertexBuffer;
using ::GfxDriver::GL::OpenGLContext;
using ::GfxDriver::GL::VboLayoutAttrToShaderAttrMap;

namespace {
bool isEnumExplicitlyDefined(const EnumRenderProperty& enumProp, int gpuId = -1) {
  if (gpuId >= 0) {
    return !enumProp.usesScaleConfig() && !enumProp.hasVboPtr(gpuId) &&
           !enumProp.hasSsboPtr(gpuId);
  } else {
    return !enumProp.usesScaleConfig() && !enumProp.hasVboPtr() && !enumProp.hasSsboPtr();
  }
}

void buildInstancedGeomData(
    ::GfxDriver::GL::GLResourceManager& rsrcMgr,
    ::GfxDriver::GL::GLVertexBufferShPtr& instancedGeomVboPtr,
    ::GfxDriver::GL::GLIndexBufferShPtr& instancedGeomIboPtr,
    std::vector<::GfxDriver::GL::IndirectDrawIndexData>& geomFillData,
    std::vector<::GfxDriver::GL::IndirectDrawVertexData>& geomStrokeData) {
  // clang-format off
  if (!instancedGeomVboPtr) {
    std::vector<float> rectData({
        -0.5,    -0.5,  0,       0,     0.5,    -0.5,    1,       0,      0.5,    0.5,     1,      1,      -0.5,
        0.5,     0,     1,  // circle
        -0.5,    -0.5,  0,       0,     0.5,    -0.5,    1,       0,      0.5,    0.5,     1,      1,      -0.5,
        0.5,     0,     1,       -0.5,  -0.5,   0,       0,       0.5,    -0.5,   1,       0,      0.5,    0.5,
        1,       1,  // square
        -0.1667, -0.5,  0.3333,  0.0,   0.1667, -0.5,    0.6667,  0.0,    0.1667, -0.1667, 0.6667, 0.3333, 0.5,
        -0.1667, 1.0,   0.3333,  0.5,   0.1667, 1.0,     0.6667,  0.1667, 0.1667, 0.6667,  0.6667, 0.1667, 0.5,
        0.6667,  1.0,   -0.1667, 0.5,   0.3333, 1.0,     -0.1667, 0.1667, 0.3333, 0.6667,  -0.5,   0.1667, 0.0,
        0.6667,  -0.5,  -0.1667, 0.0,   0.3333, -0.1667, -0.1667, 0.3333, 0.3333, -0.1667, -0.5,   0.3333, 0.0,
        0.1667,  -0.5,  0.6667,  0.0,   0.1667, -0.1667, 0.6667,  0.3333,  // cross
        0.0,     -0.5,  0.5,     0.0,   0.5,    0.0,     1.0,     0.5,    0.0,    0.5,     0.5,    1.0,    -0.5,
        0.0,     0.0,   0.5,     0.0,   -0.5,   0.5,     0.0,     0.5,    0.0,    1.0,     0.5,    0.0,    0.5,
        0.5,     1.0,  // diamond
        -0.5,    -0.5,  0.0,     0.0,   0.5,    -0.5,    1.0,     0.0,    0.0,    0.5,     0.5,    1.0,    -0.5,
        -0.5,    0.0,   0.0,     0.5,   -0.5,   1.0,     0.0,     0.0,    0.5,    0.5,     1.0,  // triangle-up
        0.0,     -0.5,  0.5,     0.0,   0.5,    0.5,     1.0,     1.0,    -0.5,   0.5,     0.0,    1.0,    0.0,
        -0.5,    0.5,   0.0,     0.5,   0.5,    1.0,     1.0,     -0.5,   0.5,    0.0,     1.0,  // triangle-down
        -0.5,    -0.5,  0.0,     0.0,   0.5,    0.0,     1.0,     0.5,    -0.5,   0.5,     0.0,    1.0,    -0.5,
        -0.5,    0.0,   0.0,     0.5,   0.0,    1.0,     0.5,     -0.5,   0.5,    0.0,     1.0,  // triangle-right
        0.5,     -0.5,  1.0,     0.0,   0.5,    0.5,     1.0,     1.0,    -0.5,   0.0,     0.0,    0.5,    0.5,
        -0.5,    1.0,   0.0,     0.5,   0.5,    1.0,     1.0,     -0.5,   0.0,    0.0,     0.5,  // triangle-left
        -0.5,    -0.25, 0.0,     0.25,  0.0,    -0.5,    0.5,     0.0,    0.5,    -0.25,   1.0,    0.25,   0.5,
        0.25,    1.0,   0.75,    0.0,   0.5,    0.5,     1.0,     -0.5,   0.25,   0.0,     0.75,   -0.5,   -0.25,
        0.0,     0.25,  0.0,     -0.5,  0.5,    0.0,     0.5,     -0.25,  1.0,    0.25,  // hexagon-horiz
        -0.25,   -0.5,  0.25,    0.0,   0.25,   -0.5,    0.75,    0.0,    0.5,    0.0,     1.0,    0.5,    0.25,
        0.5,     0.75,  1.0,     -0.25, 0.5,    0.25,    1.0,     -0.5,   0.0,    0.0,     0.5,    -0.25,  -0.5,
        0.25,    0.0,   0.25,    -0.5,  0.75,   0.0,     0.5,     0.0,    1.0,    0.5,  // hexagon-vert
    });
    std::vector<unsigned int> rectIbo({
        0,  1,  2,  0,  2,  3,                                                   // circle
        4,  5,  6,  4,  6,  7,                                                   // square
        11, 12, 13, 11, 13, 22, 21, 14, 15, 21, 15, 20, 19, 16, 17, 19, 17, 18,  // cross
        26, 27, 28, 26, 28, 29,                                                  // diamond
        33, 34, 35,                                                              // triangle-up
        39, 40, 41,                                                              // triangle-down
        45, 46, 47,                                                              // triangle-right
        51, 52, 53,                                                              // triangle-left
        57, 58, 59, 57, 59, 60, 57, 60, 62, 62, 60, 61,                          // hexagon-horiz
        71, 66, 70, 66, 69, 70, 66, 67, 69, 67, 68, 69,                          // hexagon-vert
    });
    // clang-format on

    if (!geomFillData.size()) {
      geomFillData = {{6, 0},
                      {6, 6},
                      {18, 12},
                      {6, 30},
                      {3, 36},
                      {3, 39},
                      {3, 42},
                      {3, 45},
                      {12, 48},
                      {12, 60}};
      geomStrokeData = {{4, 0},
                        {7, 4},
                        {15, 11},
                        {7, 26},
                        {6, 33},
                        {6, 39},
                        {6, 45},
                        {6, 51},
                        {9, 57},
                        {9, 66}};
    }
    auto rectLayoutPtr = std::make_shared<GLInterleavedBufferLayout>();
    rectLayoutPtr->addAttribute<float>("x");
    rectLayoutPtr->addAttribute<float>("y");
    rectLayoutPtr->addAttribute<float>("u");
    rectLayoutPtr->addAttribute<float>("v");
    instancedGeomVboPtr = rsrcMgr.createVertexBuffer(rectData, rectLayoutPtr);
    instancedGeomIboPtr = rsrcMgr.createIndexBuffer(rectIbo);
  }
}

SymbolMark::CoordDimensionTypes getPosAndDimensionTypes(
    const rapidjson::Pointer& xJsonPath,
    const rapidjson::Pointer& x2JsonPath,
    const rapidjson::Pointer& xcJsonPath,
    const rapidjson::Pointer& yJsonPath,
    const rapidjson::Pointer& y2JsonPath,
    const rapidjson::Pointer& ycJsonPath) {
  SymbolMark::CoordinateType x(SymbolMark::CoordinateType::PRIMARY),
      y(SymbolMark::CoordinateType::PRIMARY);
  SymbolMark::DimensionType width(SymbolMark::DimensionType::VALUE),
      height(SymbolMark::DimensionType::VALUE);
  if (!RapidJSONUtils::isValidPath(xJsonPath)) {
    if (RapidJSONUtils::isValidPath(x2JsonPath)) {
      x = SymbolMark::CoordinateType::SECONDARY;
    } else if (RapidJSONUtils::isValidPath(xcJsonPath)) {
      x = SymbolMark::CoordinateType::CENTER;
    }
  } else if (RapidJSONUtils::isValidPath(x2JsonPath)) {
    width = SymbolMark::DimensionType::COORDS;
  }

  if (!RapidJSONUtils::isValidPath(yJsonPath)) {
    if (RapidJSONUtils::isValidPath(y2JsonPath)) {
      y = SymbolMark::CoordinateType::SECONDARY;
    } else if (RapidJSONUtils::isValidPath(ycJsonPath)) {
      y = SymbolMark::CoordinateType::CENTER;
    }
  } else if (RapidJSONUtils::isValidPath(y2JsonPath)) {
    height = SymbolMark::DimensionType::COORDS;
  }

  return {x, y, width, height};
}

const RenderProperty<float>* getPropFromCoordType(
    const SymbolMark::CoordinateType coord_type,
    const RenderProperty<float>& primary,
    const RenderProperty<float>& secondary,
    const RenderProperty<float>& center) {
  switch (coord_type) {
    case SymbolMark::CoordinateType::PRIMARY:
      return &primary;
    case SymbolMark::CoordinateType::SECONDARY:
      return &secondary;
    case SymbolMark::CoordinateType::CENTER:
      return &center;
  }
  CHECK(false);
  return nullptr;
}
}  // namespace

std::vector<::GfxDriver::GL::IndirectDrawIndexData> SymbolMark::geomFillData = {};
std::vector<::GfxDriver::GL::IndirectDrawVertexData> SymbolMark::geomStrokeData = {};

SymbolMark::SymbolMark(const JSONLocation& obj_loc, QueryRendererContext& ctx)
    : BaseMark(GeomType::LEGACY_SYMBOLS,
               ctx,
               obj_loc,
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
    , _lineJoin(this,
                "lineJoin",
                QueryDataType::LINE_JOIN_ENUM,
                ctx,
                false,
                true,
                false,
                convertStringToLineJoinEnum)
    ,  // lineJoin, do not support scales at first
    _miterLimit(this, "miterLimit", ctx, false)
    ,

    _posDimTypes({CoordinateType::PRIMARY,
                  CoordinateType::PRIMARY,
                  DimensionType::VALUE,
                  DimensionType::VALUE}) {
  _usedFillProps = {&_shape,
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
                    &_fillOpacity};

  _usedStrokeProps = {&_shape,
                      &_x,
                      &_x2,
                      &_xc,
                      &_y,
                      &_y2,
                      &_yc,
                      &_width,
                      &_height,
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

SymbolMark::~SymbolMark() {}

BaseRenderPropertyConstSet SymbolMark::_getUsedProps() const {
  BaseRenderPropertyConstSet rtn(_usedFillPropsConst);
  rtn.insert(_usedStrokePropsConst.begin(), _usedStrokePropsConst.end());
  return rtn;
}

void SymbolMark::_initPropertiesFromJSONObj(const JSONLocation& obj_loc,
                                            const bool dataChanged,
                                            const bool init) {
  const auto prop_loc = obj_loc.getMember(JSONSchema_v1::Marks::kPropertiesProp);
  RUNTIME_EX_ASSERT(
      prop_loc.isValid(),
      RapidJSONUtils::createJsonParseError(
          obj_loc,
          "Mark objects must have a \"" +
              std::string(JSONSchema_v1::Marks::kPropertiesProp) + "\" property."));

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
                 [this](const std::string& prop_name, const JSONLocation& shape_loc) {
                   RUNTIME_EX_ASSERT(
                       shape_loc.isObject() || shape_loc.isInt() ||
                           shape_loc.isUint64() || shape_loc.isString(),
                       RapidJSONUtils::createJsonParseError(
                           shape_loc,
                           "\"" + prop_name +
                               "\" symbol mark property must be a scale/data reference "
                               "or an enum value (i.e. an int or a string)"));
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

    if (_doStroke() != preDoStroke) {
      setShaderDirty();
    }

    _initIds(dataChanged);

    if (init || dataChanged) {
      _updateProps(_getUsedProps());
    }
  }
}

bool SymbolMark::_doFill() {
  return (_fillColor.isDataDriven() || _fillColor.getUniformValue().opacity() > 0) &&
         (_fillOpacity.isDataDriven() || _fillOpacity.getUniformValue() > 0) &&
         (_opacity.isDataDriven() || _opacity.getUniformValue() > 0);
}

bool SymbolMark::_doStroke() {
  return (_strokeWidth.isDataDriven() || _strokeWidth.getUniformValue() > 0) &&
         (_strokeColor.isDataDriven() || _strokeColor.getUniformValue().opacity() > 0) &&
         (_strokeOpacity.isDataDriven() || _strokeOpacity.getUniformValue() > 0) &&
         (_opacity.isDataDriven() || _opacity.getUniformValue() > 0);
}

void SymbolMark::_buildShaders(ShaderBuilderVector& builders,
                               const BaseRenderPropertyConstSet& props) {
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

  // Inject additional code (prop types, scales, projection, casting, etc.)
  BaseMark::_insertPropertyCodeInShaderBuilders(
      builders, props, MarkProjectionShaderPolicy({&_x, &_x2, &_xc, &_y, &_y2, &_yc}));
}

void SymbolMark::_updateShader() {
  if (!_shaderDirty || !_perGpuData.size() || _isEmpty || !_ctx.isReadyForRender(*this)) {
    // early out
    return;
  }

  ShaderBuilderVector fill_builders, stroke_builders, circle_stroke_builders;
  GfxDriver::SubroutineMap fill_subroutine_map, stroke_subroutine_map,
      circle_stroke_subroutine_map;
#ifndef HAVE_SPIRV
  std::vector<std::string> poly_shaders, stroke_shaders;
#else
  std::vector<GfxDriver::spirv_t> poly_spirv, stroke_spirv;
#endif

  const bool static_shape = isEnumExplicitlyDefined(_shape);
  const bool do_fill = _doFill();
  bool requires_circle_shaders =
      (!static_shape ||
       _shape.getUniformValue() == static_cast<int>(SymbolShapeType::CIRCLE));
  bool requires_non_circle_shaders =
      (!static_shape ||
       _shape.getUniformValue() != static_cast<int>(SymbolShapeType::CIRCLE));

  auto& shader_mgr = _ctx.getShaderManager();
  if (do_fill) {
    auto fill_vert_builder = shader_mgr.createBuilder("Marks/symbolTemplate.vert");
    auto fill_frag_builder = shader_mgr.createBuilder("Marks/symbolTemplate.frag");

    fill_vert_builder->replaceFirstTag(
        "computeX", std::to_string(static_cast<int>(_posDimTypes.xType)));
    fill_vert_builder->replaceFirstTag(
        "computeY", std::to_string(static_cast<int>(_posDimTypes.yType)));
    fill_vert_builder->replaceFirstTag(
        "computeWidth", std::to_string(static_cast<int>(_posDimTypes.widthType)));
    fill_vert_builder->replaceFirstTag(
        "computeHeight", std::to_string(static_cast<int>(_posDimTypes.heightType)));
    fill_vert_builder->replaceFirstTag("isFillPass", "1");
    fill_frag_builder->replaceFirstTag("isFillPass", "1");

    BaseMark::_setKeyInShaderBuilder(*fill_vert_builder);
    BaseMark::_setColorConvertSubroutines(*fill_vert_builder, _fillColor);
    _buildSubroutineBindings(*fill_vert_builder, _usedFillPropsConst);

    if (requires_circle_shaders) {
      // TODO(scb) this is inefficient, but this Mark is the only place we try something
      // like this.
      // A possible alternate option would allow replacing a builder operation, allowing
      // shader strings to be constructed with different tag replacements, without having
      // to copy the builder
      auto circle_vert_builder = shader_mgr.cloneBuilder(*fill_vert_builder);
      auto circle_frag_builder = shader_mgr.cloneBuilder(*fill_frag_builder);

      circle_vert_builder->replaceFirstTag("isCircle", "1");
      circle_frag_builder->replaceFirstTag("isCircle", "1");

      fill_builders.push_back(std::move(circle_vert_builder));
      fill_builders.push_back(std::move(circle_frag_builder));
    }

    if (requires_non_circle_shaders) {
      fill_vert_builder->replaceFirstTag("isCircle", "0");
      fill_frag_builder->replaceFirstTag("isCircle", "0");
      fill_builders.push_back(std::move(fill_vert_builder));
      fill_builders.push_back(std::move(fill_frag_builder));
    }

    _buildShaders(fill_builders, _usedFillPropsConst);
    fill_subroutine_map = shader_mgr.mergeSubroutineMaps(fill_builders);
  }

  const bool do_stroke = _doStroke();
  if (do_stroke) {
    auto stroke_vert_builder = shader_mgr.createBuilder("Marks/symbolTemplate.vert");

    stroke_vert_builder->replaceFirstTag(
        "computeX", std::to_string(static_cast<int>(_posDimTypes.xType)));
    stroke_vert_builder->replaceFirstTag(
        "computeY", std::to_string(static_cast<int>(_posDimTypes.yType)));
    stroke_vert_builder->replaceFirstTag(
        "computeWidth", std::to_string(static_cast<int>(_posDimTypes.widthType)));
    stroke_vert_builder->replaceFirstTag(
        "computeHeight", std::to_string(static_cast<int>(_posDimTypes.heightType)));

    BaseMark::_setKeyInShaderBuilder(*stroke_vert_builder);

    stroke_vert_builder->replaceFirstTag("isFillPass", "0");
    BaseMark::_setColorConvertSubroutines(*stroke_vert_builder, _strokeColor);
    _buildSubroutineBindings(*stroke_vert_builder, _usedStrokePropsConst);

    if (requires_circle_shaders) {
      auto circle_stroke_vert_builder = shader_mgr.cloneBuilder(*stroke_vert_builder);
      auto circle_stroke_frag_builder =
          shader_mgr.createBuilder("Marks/symbolTemplate.frag");

      circle_stroke_vert_builder->replaceFirstTag("isCircle", "1");
      circle_stroke_frag_builder->replaceFirstTag("isCircle", "1");
      circle_stroke_frag_builder->replaceFirstTag("isFillPass", "0");

      circle_stroke_builders.push_back(std::move(circle_stroke_vert_builder));
      circle_stroke_builders.push_back(std::move(circle_stroke_frag_builder));

      _buildShaders(circle_stroke_builders, _usedStrokePropsConst);
      circle_stroke_subroutine_map =
          shader_mgr.mergeSubroutineMaps(circle_stroke_builders);
    }

    // requires non-circle shaders (stroke is geometry shader driven)
    if (requires_non_circle_shaders) {
      stroke_vert_builder->replaceFirstTag("isCircle", "0");
      auto stroke_geom_builder = shader_mgr.createBuilder("Marks/lineTemplate.geom");
      stroke_geom_builder->replaceFirstTag("doStrokeAccum", "0");
      auto stroke_frag_builder = shader_mgr.createBuilder("Marks/lineTemplate.frag");
      stroke_builders.push_back(std::move(stroke_vert_builder));
      stroke_builders.push_back(std::move(stroke_frag_builder));
      stroke_builders.push_back(std::move(stroke_geom_builder));

      _buildShaders(stroke_builders, _usedStrokePropsConst);
      stroke_subroutine_map = shader_mgr.mergeSubroutineMaps(stroke_builders);
    }
  }

  // Driving symbol shape with a scale DOES NOT WORK with stroke when using legacy
  // symbols (this was broken prior to shader builder integration). Fill is fine.
  // We aren't using that mode in production anymore but I would like to get it fixed.
  // My suspicion is the VAO is broken but it could be something else entirely.
  // NOTES: There are 4 possible combinations of stroke shaders:
  //  1 - no stroke, therefore no stroke shaders at all
  //  2 - circle only. extraStrokeShaders will be size 1 and it will be a circle shader
  //  with `shapeu` vertex attribute.
  //  3 - only shapes other than circle. extraStrokeShaders will be size 1 and it will be
  //  the geometry shader based stroke shader and will not have a `shapeu` attribute
  //  4 - both circle and non-circle shapes supported (shape is scale driven). In this
  //      case extraStrokeShaders will be size 2, the first shader will be the circle
  //      shader and have a `shapeu` vertex attribute, the second shader will be the
  //      shader that generates geometry for all the other symbol shapes
  GfxDriver::DeviceContext::ContextGuard ctx_guard(nullptr, true);
  for (auto& itr : _perGpuData) {
    auto& qrmGpuData = itr.second.getRootPerGpuData();
    ctx_guard.activate(&qrmGpuData.getDeviceContext());

    auto& rsrcMgr = qrmGpuData.getResourceManager();
    // remove any existing shaders
    itr.second.shaderPtr.reset();
    itr.second.extraFillShaders.clear();
    itr.second.strokeShaderPtr.reset();
    itr.second.extraStrokeShaders.clear();

    if (do_fill) {
      itr.second.extraFillShaders.resize(fill_builders.size() / 2);
      for (size_t i = 0; i < fill_builders.size(); i += 2) {
#ifndef HAVE_SPIRV
        itr.second.extraFillShaders[i / 2] =
            rsrcMgr.createShader(shader_mgr.buildGlsl(*fill_builders[i]),
                                 shader_mgr.buildGlsl(*fill_builders[i + 1]));
        itr.second.extraFillShaders[i / 2]->setSubroutines(fill_subroutine_map);
#else
        itr.second.extraFillShaders[i / 2] = rsrcMgr.createShader(
            shader_mgr.buildSpirv(*fill_builders[i], GfxDriver::ShaderStage::kVertex),
            shader_mgr.buildSpirv(*fill_builders[i + 1],
                                  GfxDriver::ShaderStage::kFragment),
            GfxDriver::spirv_t());
#endif
      }
      itr.second.shaderPtr = itr.second.extraFillShaders[0];
    }

    if (do_stroke) {
      // circle shader needs to be first in the list to match enum ordering
      // and other downstream code (like VAO setup).
      if (circle_stroke_builders.size() > 0) {
#ifndef HAVE_SPIRV
        itr.second.extraStrokeShaders.emplace_back(
            rsrcMgr.createShader(shader_mgr.buildGlsl(*circle_stroke_builders[0]),
                                 shader_mgr.buildGlsl(*circle_stroke_builders[1])));
        itr.second.extraStrokeShaders.back()->setSubroutines(
            circle_stroke_subroutine_map);
#else
        itr.second.extraStrokeShaders.emplace_back(
            rsrcMgr.createShader(shader_mgr.buildSpirv(*circle_stroke_builders[0],
                                                       GfxDriver::ShaderStage::kVertex),
                                 shader_mgr.buildSpirv(*circle_stroke_builders[1],
                                                       GfxDriver::ShaderStage::kFragment),
                                 GfxDriver::spirv_t()));
#endif
      }
      // Now add the non-circle shader (which has a geometry shader)
      if (stroke_builders.size()) {
#ifndef HAVE_SPIRV
        itr.second.extraStrokeShaders.emplace_back(
            rsrcMgr.createShader(shader_mgr.buildGlsl(*stroke_builders[0]),
                                 shader_mgr.buildGlsl(*stroke_builders[1]),
                                 shader_mgr.buildGlsl(*stroke_builders[2])));
        itr.second.extraStrokeShaders.back()->setSubroutines(stroke_subroutine_map);
#else
        itr.second.extraStrokeShaders.emplace_back(rsrcMgr.createShader(
            shader_mgr.buildSpirv(*stroke_builders[0], GfxDriver::ShaderStage::kVertex),
            shader_mgr.buildSpirv(*stroke_builders[1], GfxDriver::ShaderStage::kFragment),
            shader_mgr.buildSpirv(*stroke_builders[2],
                                  GfxDriver::ShaderStage::kGeometry)));
#endif
      }
      CHECK_GT(itr.second.extraStrokeShaders.size(), 0u);
      itr.second.strokeShaderPtr = itr.second.extraStrokeShaders[0];
    }
  }

  _shaderDirty = false;

  // set the props dirty to force a rebind with the new shader
  setPropsDirty();
}

void SymbolMark::_buildFillVAO(PerGpuData& gpuData) {
  VboLayoutAttrToShaderAttrMap attrMap, instancedAttrMap;
  auto& rsrcMgr = gpuData.getResourceManager();
  auto gpuId = gpuData.getGpuId();
  auto glContext = OpenGLContext::getGLFromDevice(gpuData.getDeviceContext());

  buildInstancedGeomData(rsrcMgr,
                         gpuData.instancedGeomVboPtr,
                         gpuData.instancedGeomIboPtr,
                         geomFillData,
                         geomStrokeData);

  CHECK(gpuData.instancedGeomVboPtr->getNumBufferLayouts() == 1);

  int cnt = 0;
  int vboSize = 0;
  int itrSize = 0;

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

  gpuData.extraFillVaos.clear();
  gpuData.extraFillVaos.resize(gpuData.extraFillShaders.size());

  // FIXME(scb): This is entirely inscrutible. VAOs are going away soon
  // but let's not recreate massively nested initializer lists that require
  // a maintainer to dig through all the relevant classes to find out what
  // in the world is being constructed!!
  if (gpuData.extraFillShaders.size() == 1) {
    // using the vertex attribute to identify the circle shader
    if (gpuData.extraFillShaders[0]->hasVertexAttribute("shapeu")) {
      instancedAttrMap = {
          {{gpuData.instancedGeomVboPtr,
            gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
           {{"x", "shapeposx"}, {"y", "shapeposy"}, {"u", "shapeu"}, {"v", "shapev"}}}};
    } else {
      instancedAttrMap = {{{gpuData.instancedGeomVboPtr,
                            gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
                           {{"x", "shapeposx"}, {"y", "shapeposy"}}}};
    }

    gpuData.extraFillVaos[0] = rsrcMgr.createInstancingVertexArray(
        instancedAttrMap, attrMap, 1, gpuData.instancedGeomIboPtr);
  } else if (gpuData.extraFillShaders.size() > 1) {
    CHECK(gpuData.extraFillShaders.size() == 2);
    // The circle will be the first shader
    instancedAttrMap = {
        {{gpuData.instancedGeomVboPtr,
          gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
         {{"x", "shapeposx"}, {"y", "shapeposy"}, {"u", "shapeu"}, {"v", "shapev"}}}};
    glContext->bindShader(gpuData.extraFillShaders[0]);
    gpuData.extraFillVaos[0] = rsrcMgr.createInstancingVertexArray(
        instancedAttrMap, attrMap, 1, gpuData.instancedGeomIboPtr);

    instancedAttrMap = {{{gpuData.instancedGeomVboPtr,
                          gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
                         {{"x", "shapeposx"}, {"y", "shapeposy"}}}};
    for (size_t i = 1; i < gpuData.extraFillShaders.size(); ++i) {
      glContext->bindShader(gpuData.extraFillShaders[i]);
      gpuData.extraFillVaos[i] = rsrcMgr.createInstancingVertexArray(
          instancedAttrMap, attrMap, 1, gpuData.instancedGeomIboPtr);
    }
  }

  CHECK(gpuData.extraFillVaos.size());
  gpuData.vaoPtr = gpuData.extraFillVaos[0];
}

// Driving symbol shape with a scale DOES NOT WORK with stroke when using legacy
// symbols (this was broken prior to shader builder integration). We aren't using
// that mode in production anymore but I would like to get it fixed. My suspicion is
// the VAO is broken but it could be something else entirely.
// NOTES: There are 4 possible combinations of stroke shaders:
//  1 - no stroke, therefore no stroke shaders at all and we shouldn't be here
//  2 - circle only. extraStrokeShaders will be size 1 and it will be a circle shader with
//      `shapeu` vertex attribute.
//  3 - only shapes other than circle. extraStrokeShaders will be size 1 and it will be
//  the
//      geometry shader based stroke shader and will not have a `shapeu` attribute
//  4 - both circle and non-circle shapes supported (shape is scale driven). In this case
//      extraStrokeShaders will be size 2, the first shader will be the circle shader
//      and have a `shapeu` vertex attribute, the second shader will be the shader that
//      generates geometry for all the other symbol shapes
void SymbolMark::_buildStrokeVAO(PerGpuData& gpuData) {
  VboLayoutAttrToShaderAttrMap attrMap, instancedAttrMap;
  auto& rsrcMgr = gpuData.getResourceManager();
  auto gpuId = gpuData.getGpuId();
  auto glContext = OpenGLContext::getGLFromDevice(gpuData.getDeviceContext());
  buildInstancedGeomData(rsrcMgr,
                         gpuData.instancedGeomVboPtr,
                         gpuData.instancedGeomIboPtr,
                         geomFillData,
                         geomStrokeData);

  CHECK(gpuData.instancedGeomVboPtr->getNumBufferLayouts() == 1);
  instancedAttrMap = {
      {{gpuData.instancedGeomVboPtr,
        gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
       {{"x", "shapeposx"}, {"y", "shapeposy"}, {"u", "shapeu"}, {"v", "shapev"}}}};

  int cnt = 0;
  int vboSize = 0;
  int itrSize = 0;

  for (auto& itr : _propBufLocState.vboProps) {
    if (!gpuData.strokeShaderPtr->hasVertexAttribute(itr->getName())) {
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

  gpuData.extraStrokeVaos.clear();
  gpuData.extraStrokeVaos.resize(gpuData.extraStrokeShaders.size());

  if (gpuData.extraStrokeShaders.size() == 1) {
    // is this a circle (this is fragile)
    if (gpuData.extraStrokeShaders[0]->hasVertexAttribute("shapeu")) {
      instancedAttrMap = {
          {{gpuData.instancedGeomVboPtr,
            gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
           {{"x", "shapeposx"}, {"y", "shapeposy"}, {"u", "shapeu"}, {"v", "shapev"}}}};
      gpuData.extraStrokeVaos[0] = rsrcMgr.createInstancingVertexArray(
          instancedAttrMap, attrMap, 1, gpuData.instancedGeomIboPtr);
    } else {
      instancedAttrMap = {{{gpuData.instancedGeomVboPtr,
                            gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
                           {{"x", "shapeposx"}, {"y", "shapeposy"}}}};
      gpuData.extraStrokeVaos[0] =
          rsrcMgr.createInstancingVertexArray(instancedAttrMap, attrMap, 1);
    }
  } else if (gpuData.extraStrokeShaders.size() > 1) {
    CHECK(gpuData.extraStrokeShaders.size() == 2);
    // The circle will be the first shader
    instancedAttrMap = {
        {{gpuData.instancedGeomVboPtr,
          gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
         {{"x", "shapeposx"}, {"y", "shapeposy"}, {"u", "shapeu"}, {"v", "shapev"}}}};
    glContext->bindShader(gpuData.extraStrokeShaders[0]);
    gpuData.extraStrokeVaos[0] = rsrcMgr.createInstancingVertexArray(
        instancedAttrMap, attrMap, 1, gpuData.instancedGeomIboPtr);

    instancedAttrMap = {{{gpuData.instancedGeomVboPtr,
                          gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
                         {{"x", "shapeposx"}, {"y", "shapeposy"}}}};
    for (size_t i = 1; i < gpuData.extraStrokeShaders.size(); ++i) {
      glContext->bindShader(gpuData.extraStrokeShaders[i]);
      gpuData.extraStrokeVaos[i] =
          rsrcMgr.createInstancingVertexArray(instancedAttrMap, attrMap, 1);
    }
  }

  CHECK(gpuData.extraStrokeVaos.size());
  gpuData.strokeVaoPtr = gpuData.extraStrokeVaos[0];
}

void SymbolMark::_buildSubroutineBindings(ShaderBuilder& builder,
                                          const BaseRenderPropertyConstSet& props) {
  for (auto prop : _propBufLocState.vboProps) {
    if ((props.find(prop) != props.end()) || prop->hasAccumulatorScale()) {
      const auto& scaleRefPtr = prop->getScaleReference();
      if (scaleRefPtr != nullptr) {
        scaleRefPtr->buildSubroutineBindings(builder, "_" + prop->getName());
      }
    }
  }

  for (auto prop : _propBufLocState.uniformProps) {
    if ((props.find(prop) != props.end()) || prop->hasAccumulatorScale()) {
      const auto& scaleRefPtr = prop->getScaleReference();
      if (scaleRefPtr != nullptr) {
        scaleRefPtr->buildSubroutineBindings(builder, "_" + prop->getName());
      }
    }
  }
}

void SymbolMark::_bindUniformProperties(const BaseRenderPropertyConstSet& props,
                                        ::GfxDriver::GL::GLShader* activeShader) {
  BaseMark::_bindKeyPropUniformAttributes(activeShader);
  for (auto prop : _propBufLocState.vboProps) {
    if ((props.find(prop) != props.end() &&
         activeShader->hasVertexAttribute(prop->getName())) ||
        prop->hasAccumulatorScale()) {
      const auto& scaleRefPtr = prop->getScaleReference();
      if (scaleRefPtr != nullptr) {
        scaleRefPtr->bindUniforms(*activeShader, "_" + prop->getName());
      }
    }
  }

  for (auto prop : _propBufLocState.uniformProps) {
    if ((props.find(prop) != props.end() &&
         activeShader->hasUniformAttribute(prop->getName())) ||
        prop->hasAccumulatorScale()) {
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

  float pivotx = (_posDimTypes.xType == CoordinateType::CENTER ? 0.0f : 0.5f);
  float pivoty = (_posDimTypes.yType == CoordinateType::CENTER ? 0.0f : 0.5f);

  activeShader->setUniformAttribute("uViewProjMatrix",
                                    _ctx.getViewProjMatrix().getDataArrayRef());
  activeShader->setUniformAttribute("uPivotx", pivotx);
  activeShader->setUniformAttribute("uPivoty", pivoty);
}

void SymbolMark::_updateRenderPropertyGpuResources(const QueryRendererContext& ctx,
                                                   const std::set<GpuId>& usedGpus,
                                                   const std::set<GpuId>& unusedGpus) {
  BaseRenderPropertySet props(_usedFillProps);
  props.insert(_usedStrokeProps.begin(), _usedStrokeProps.end());
  for (auto prop : props) {
    prop->initGpuResources(ctx, usedGpus, unusedGpus);
  }
}

bool SymbolMark::draw(OpenGLContext* glContext, const GpuId& gpuId) {
  // NOTE: shader should have been updated before calling this
  auto itr = _perGpuData.find(gpuId);
  if (itr == _perGpuData.end() || _isEmpty) {
    return false;
  }

  auto& qrmGpuData = itr->second.getRootPerGpuData();
  CHECK(qrmGpuData.getGpuId() == glContext->getGpuId());

#if GLRENDERER_PROFILE_MODE == GLRENDERER_PROFILE_CPU_AND_GPU
  GfxDriver::GL::GLTimerQuery gltimer;
  gltimer.start();
#endif

  const auto currEnableDepth = glContext->getAttr<bool>(GL_DEPTH_TEST);
  const auto currClearDepth = glContext->getAttr<float>(GL_DEPTH_CLEAR_VALUE);
  const auto currDepthFunc = glContext->getAttr<GLenum>(GL_DEPTH_FUNC);

  ScopeGuard const depthtestScopeGuard =
      [glContext, currEnableDepth, currDepthFunc, currClearDepth] {
        glContext->setEnabled(GL_DEPTH_TEST, currEnableDepth);
        glContext->setDepthFunc(currDepthFunc);
        glContext->setClearDepth(currClearDepth);
      };

  glContext->enable(GL_DEPTH_TEST);
  glContext->setClearDepth(0.0f);
  glContext->setDepthFunc(GL_GEQUAL);
  glContext->clearDepth();

  // now draw symbols, starting with fill
  if (itr->second.shaderPtr) {
    CHECK(itr->second.vaoPtr);

    if (isEnumExplicitlyDefined(_shape, gpuId)) {
      glContext->bindShader(itr->second.shaderPtr);
      glContext->bindVertexArray(itr->second.vaoPtr);
      _bindUniformProperties(_usedFillPropsConst, itr->second.shaderPtr.get());

      const auto numInstances = itr->second.vaoPtr->numInstances();
      itr->second.shaderPtr->setUniformAttribute(
          "totalNumInstances", std::max(static_cast<int>(numInstances) - 1, 1));

      auto idx = _shape.getUniformValue();
      itr->second.shaderPtr->setUniformAttribute("currShapeType", idx);

      if (hasProjection()) {
        ShaderUtils::bindViewportToShader(
            glContext, itr->second.shaderPtr, ShaderUtils::ViewportBindMode::HeightWidth);
      }

      glContext->drawInstancedIndexBuffers(GL_TRIANGLES,
                                           geomFillData[idx].firstIndex,
                                           geomFillData[idx].count,
                                           0,
                                           numInstances);
    } else {
      // TODO(croot): if a scale is being used, just traverse the shapes that are
      // actually used in the scale.
      // TODO(croot): do a pre-compute pass that will A) compute all the scales first
      // to avoid duplicating efforts in multiple passes and B) possibly sort by
      // shape type and draw instanced vertex buffers for each sorted shape (with
      // associated instance count). The latter sort and possibly shape counts could be
      // done in sql if we had a structured API

      CHECK(itr->second.extraFillShaders.size() == 2 &&
            itr->second.extraFillVaos.size() == 2);

      // do circle first, it's rendered differently than the rest, so it
      // uses a different shader. Circle shader will be the first one in
      // the extra list
      auto shaderPtr = itr->second.extraFillShaders[0];
      auto vaoPtr = itr->second.extraFillVaos[0];
      glContext->bindShader(shaderPtr);
      glContext->bindVertexArray(vaoPtr);

      if (hasProjection()) {
        ShaderUtils::bindViewportToShader(
            glContext, shaderPtr, ShaderUtils::ViewportBindMode::HeightWidth);
      }

      _bindUniformProperties(_usedFillPropsConst, shaderPtr.get());
      auto numInstances = vaoPtr->numInstances();
      shaderPtr->setUniformAttribute("totalNumInstances",
                                     std::max(static_cast<int>(numInstances) - 1, 1));

      const auto circleIdx = static_cast<int>(SymbolShapeType::CIRCLE);
      shaderPtr->setUniformAttribute("currShapeType", circleIdx);
      glContext->drawInstancedIndexBuffers(GL_TRIANGLES,
                                           geomFillData[circleIdx].firstIndex,
                                           geomFillData[circleIdx].count,
                                           0,
                                           numInstances);

      shaderPtr = itr->second.extraFillShaders[1];
      vaoPtr = itr->second.extraFillVaos[1];
      glContext->bindShader(shaderPtr);
      glContext->bindVertexArray(vaoPtr);

      if (hasProjection()) {
        ShaderUtils::bindViewportToShader(
            glContext, shaderPtr, ShaderUtils::ViewportBindMode::HeightWidth);
      }

      _bindUniformProperties(_usedFillPropsConst, shaderPtr.get());
      numInstances = vaoPtr->numInstances();
      shaderPtr->setUniformAttribute("totalNumInstances",
                                     std::max(static_cast<int>(numInstances) - 1, 1));
      for (int i = 0; i < static_cast<int>(SymbolShapeType::MAX_SHAPE_TYPE); ++i) {
        if (i == circleIdx) {
          continue;
        }
        shaderPtr->setUniformAttribute("currShapeType", i);
        glContext->drawInstancedIndexBuffers(GL_TRIANGLES,
                                             geomFillData[i].firstIndex,
                                             geomFillData[i].count,
                                             0,
                                             numInstances);
      }
    }
  }

  // now draw outlines
  if (itr->second.strokeShaderPtr) {
    CHECK(itr->second.strokeVaoPtr);

    if (isEnumExplicitlyDefined(_shape, gpuId)) {
      glContext->bindShader(itr->second.strokeShaderPtr);
      glContext->bindVertexArray(itr->second.strokeVaoPtr);
      _bindUniformProperties(_usedStrokePropsConst, itr->second.strokeShaderPtr.get());
      const auto numInstances = itr->second.strokeVaoPtr->numInstances();
      itr->second.strokeShaderPtr->setUniformAttribute(
          "totalNumInstances", std::max(static_cast<int>(numInstances) - 1, 1));
      auto idx = _shape.getUniformValue();
      itr->second.strokeShaderPtr->setUniformAttribute("currShapeType", idx);
      if (idx == static_cast<int>(SymbolShapeType::CIRCLE)) {
        if (hasProjection()) {
          ShaderUtils::bindViewportToShader(glContext,
                                            itr->second.strokeShaderPtr,
                                            ShaderUtils::ViewportBindMode::HeightWidth);
        }
        glContext->drawInstancedIndexBuffers(GL_TRIANGLES,
                                             geomFillData[idx].firstIndex,
                                             geomFillData[idx].count,
                                             0,
                                             numInstances);
      } else {
        ShaderUtils::bindViewportToShader(
            glContext, itr->second.strokeShaderPtr, ShaderUtils::ViewportBindMode::All);
        glContext->drawInstancedVertexBuffers(GL_LINE_STRIP_ADJACENCY,
                                              geomStrokeData[idx].firstIndex,
                                              geomStrokeData[idx].count,
                                              0,
                                              numInstances);
      }
    } else {
      // TODO(croot): if a scale is being used, just traverse the shapes that are
      // actually used in the scale.
      // TODO(croot): do a pre-compute pass that will A) compute all the scales first
      // to avoid duplicating efforts in multiple passes and B) possibly sort by
      // shape type and draw instanced vertex buffers for each sorted shape (with
      // associated instance count). The latter sort and possibly shape counts could be
      // done in sql if we had a structured API

      // do circle first, it's rendered differently than the rest, so it
      // uses a different shader. Circle shader will be the first one in
      // the extra list
      auto shaderPtr = itr->second.extraStrokeShaders[0];
      auto vaoPtr = itr->second.extraStrokeVaos[0];
      glContext->bindShader(shaderPtr);
      glContext->bindVertexArray(vaoPtr);

      if (hasProjection()) {
        ShaderUtils::bindViewportToShader(
            glContext, shaderPtr, ShaderUtils::ViewportBindMode::HeightWidth);
      }

      _bindUniformProperties(_usedStrokePropsConst, shaderPtr.get());
      auto numInstances = vaoPtr->numInstances();
      shaderPtr->setUniformAttribute("totalNumInstances",
                                     std::max(static_cast<int>(numInstances) - 1, 1));

      const auto circleIdx = static_cast<int>(SymbolShapeType::CIRCLE);
      shaderPtr->setUniformAttribute("currShapeType", circleIdx);
      glContext->drawInstancedIndexBuffers(GL_TRIANGLES,
                                           geomFillData[circleIdx].firstIndex,
                                           geomFillData[circleIdx].count,
                                           0,
                                           numInstances);

      shaderPtr = itr->second.extraStrokeShaders[1];
      vaoPtr = itr->second.extraStrokeVaos[1];
      glContext->bindShader(shaderPtr);
      glContext->bindVertexArray(vaoPtr);
      _bindUniformProperties(_usedStrokePropsConst, shaderPtr.get());
      numInstances = vaoPtr->numInstances();
      shaderPtr->setUniformAttribute("totalNumInstances",
                                     std::max(static_cast<int>(numInstances) - 1, 1));

      ShaderUtils::bindViewportToShader(
          glContext, shaderPtr, ShaderUtils::ViewportBindMode::All);

      for (int i = 0; i < static_cast<int>(SymbolShapeType::MAX_SHAPE_TYPE); ++i) {
        if (i == circleIdx) {
          continue;
        }
        itr->second.strokeShaderPtr->setUniformAttribute("currShapeType", i);
        glContext->drawInstancedVertexBuffers(GL_LINE_STRIP_ADJACENCY,
                                              geomStrokeData[i].firstIndex,
                                              geomStrokeData[i].count,
                                              0,
                                              numInstances);
      }
    }
  }

#if GLRENDERER_PROFILE_MODE == GLRENDERER_PROFILE_CPU_AND_GPU
  gltimer.end();
  float elapsed = gltimer.getElapsed();
  std::cout << "SymbolMark::draw[gpuId:" << gpuId << "] Time: " << elapsed << " ms"
            << std::endl;
#endif

  return true;
}

std::vector<BaseMark::CoordAttrInfo2d> SymbolMark::getCoordProps() const {
  std::vector<CoordAttrInfo2d> rtn;
  rtn.emplace_back(getPropFromCoordType(_posDimTypes.xType, _x, _x2, _xc),
                   getPropFromCoordType(_posDimTypes.yType, _y, _y2, _yc));

  if (_posDimTypes.widthType == DimensionType::COORDS ||
      _posDimTypes.heightType == DimensionType::COORDS) {
    rtn.emplace_back(&_x2, &_y2);
  }

  return rtn;
}

SymbolMark::operator std::string() const {
  return "SymbolMark " + std::string(_ctx.getRenderSession());
}

}  // namespace QueryRenderer
