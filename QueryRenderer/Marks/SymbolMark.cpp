#include "QueryRenderer/Marks/SymbolMark.h"

#include <boost/algorithm/string/find.hpp>

#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Marks/MarkProjectionShaderPolicy.h"
#include "QueryRenderer/Marks/Utils.h"
#include "QueryRenderer/Projections/Projection.h"
#include "Shared/scope.h"

namespace QueryRenderer {

using ::GfxDriver::InterleavedBufferLayout;
using ::GfxDriver::InterleavedBufferLayoutShPtr;
using ::GfxDriver::ShaderManager;
using ::GfxDriver::ShaderStage;
using ::GfxDriver::VboLayoutAttrToShaderAttrMap;
using ::GfxDriver::VertexBuffer;
using ShaderBuilder = ::GfxDriver::ShaderManager::Builder;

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
    GfxDriver::ResourceManager& rsrcMgr,
    GfxDriver::resource_ptr<GfxDriver::BufferWrapper>& instancedGeomVboPtr,
    GfxDriver::resource_ptr<GfxDriver::BufferWrapper>& instancedGeomIboPtr,
    std::vector<GfxDriver::IndirectDrawIndexData>& geomFillData,
    std::vector<GfxDriver::IndirectDrawVertexData>& geomStrokeData) {
  // clang-format off
  if (!instancedGeomVboPtr) {
    // Attributes in 2 pairs [x, y], [u, v]
    // All vertex attributes for stroke shape first, followed by fill shape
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

        -0.5,  -0.5,    0.0,   0.0,    0.5,   -0.5,    1.0,     0.0,    0.0,    0.5,     0.5,    1.0,
        -0.5,  -0.5,    0.0,   0.0,    0.5,   -0.5,    1.0,     0.0,    0.0,    0.5,     0.5,    1.0,  // triangle-up

         0.0,  -0.5,    0.5,   0.0,    0.5,    0.5,     1.0,     1.0,    -0.5,   0.5,     0.0,    1.0,    0.0,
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

        -0.125, -0.1667,   0.0, 0.0,   0.125, -0.1667,   1.0, 0.0,    0.0, 0.8333,   0.5, 1.0,
        -0.125, -0.1667,   0.0, 0.0,   0.125, -0.1667,   1.0, 0.0,    0.0, 0.8333,   0.5, 1.0, // wedge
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
        75, 76, 77                                                               // wedge
    });
    // clang-format on

    if (!geomFillData.size()) {
      geomFillData = {{6, 0},    // circle
                      {6, 6},    // square
                      {18, 12},  // cross
                      {6, 30},   // diamond
                      {3, 36},   // triangle-up
                      {3, 39},   // triangle-down
                      {3, 42},   // triangle-right
                      {3, 45},   // triangle-left
                      {12, 48},  // hexagon-horiz
                      {12, 60},  // hexagon-vert
                      {3, 72}};  // wedge

      geomStrokeData = {{4, 0},    // circle
                        {7, 4},    // square
                        {15, 11},  // cross
                        {7, 26},   // diamond
                        {6, 33},   // triangle-up
                        {6, 39},   // triangle-down
                        {6, 45},   // triangle-right
                        {6, 51},   // triangle-left
                        {9, 57},   // hexgon-horiz
                        {9, 66},   // hexagon-vert
                        {6, 75}};  // wedge
    }

    auto rectLayoutPtr = std::make_shared<InterleavedBufferLayout>();
    rectLayoutPtr->addAttribute<float>("x");
    rectLayoutPtr->addAttribute<float>("y");
    rectLayoutPtr->addAttribute<float>("u");
    rectLayoutPtr->addAttribute<float>("v");

    // destroy any existing buffers
    if (instancedGeomVboPtr) {
      rsrcMgr.destroyBuffer(std::move(instancedGeomVboPtr));
    }
    if (instancedGeomIboPtr) {
      rsrcMgr.destroyBuffer(std::move(instancedGeomIboPtr));
    }

    // create new buffers
    // the freq below is kDynamic only because of the createWithLayout line after
    // it. Otherwise this buffer would be static (which doesn't matter in vulkan)
    instancedGeomVboPtr = rsrcMgr.createBuffer(GfxDriver::BufferType::kVertexBuffer,
                                               "SymbolMark (old) VBO",
                                               GfxDriver::BufferAccessType::kDeviceLocal,
                                               GfxDriver::BufferAccessFreq::kDynamic);
    static_cast<GfxDriver::VertexBuffer*>(instancedGeomVboPtr.get())
        ->createWithLayout(&rectData[0], rectData.size() * sizeof(float), rectLayoutPtr);
    instancedGeomIboPtr =
        rsrcMgr.createIndexBuffer("SymbolMark (old) IBO",
                                  rectIbo,
                                  GfxDriver::BufferAccessType::kDeviceLocal,
                                  GfxDriver::BufferAccessFreq::kStatic);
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

std::vector<::GfxDriver::IndirectDrawIndexData> SymbolMark::geomFillData = {};
std::vector<::GfxDriver::IndirectDrawVertexData> SymbolMark::geomStrokeData = {};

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
                    &_angle,
                    &_angleUnit,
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
                      &_angle,
                      &_angleUnit,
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

    const auto preIsStaticShape = isEnumExplicitlyDefined(_shape);
    auto preShape = static_cast<int>(SymbolShapeType::CIRCLE);
    if (preIsStaticShape) {
      preShape = _shape.getUniformValue();
    }
    initPropFunc(
        prop_loc,
        &_shape,
        [](const std::string& prop_name, const JSONLocation& shape_loc) {
          RUNTIME_EX_ASSERT(
              shape_loc.isObject() || shape_loc.isInt() || shape_loc.isUint64() ||
                  shape_loc.isString(),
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

    initPropFunc(prop_loc,
                 &_angle,
                 objNumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const JSONLocation&) { _angle.initializeValue(0.0f); });

    initPropFunc(prop_loc,
                 &_angleUnit,
                 objEnumCheck,
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const JSONLocation&) {
                   _angleUnit.initializeValue(static_cast<int>(AngleUnit::kDegrees));
                 });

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
  RENDER_LOG_SCOPE();
  if (!_shaderDirty || !_perGpuData.size() || _isEmpty || !_ctx.isReadyForRender(*this)) {
    // early out
    RENDER_LOG() << "nothing to do";
    return;
  }
  RENDER_LOG() << "building shaders";

  ShaderManager::BuilderUqPtrVector circle_fill_builders, geom_fill_builders;
  ShaderManager::BuilderUqPtrVector circle_stroke_builders, geom_stroke_builders;

  const bool is_static_shape = isEnumExplicitlyDefined(_shape);
  const bool do_fill = _doFill();
  bool requires_circle_shaders =
      (!is_static_shape ||
       _shape.getUniformValue() == static_cast<int>(SymbolShapeType::CIRCLE));
  bool requires_non_circle_shaders =
      (!is_static_shape ||
       _shape.getUniformValue() != static_cast<int>(SymbolShapeType::CIRCLE));

  auto& shader_mgr = _ctx.getShaderManager();
  if (do_fill) {
    circle_fill_builders = shader_mgr.createBuilderVector(
        {{"Marks/symbolTemplate.vert"}, {"Marks/symbolTemplate.frag"}});

    // vertex shader
    circle_fill_builders[0]->replaceFirstTag(
        "computeX", std::to_string(static_cast<int>(_posDimTypes.xType)));
    circle_fill_builders[0]->replaceFirstTag(
        "computeY", std::to_string(static_cast<int>(_posDimTypes.yType)));
    circle_fill_builders[0]->replaceFirstTag(
        "computeWidth", std::to_string(static_cast<int>(_posDimTypes.widthType)));
    circle_fill_builders[0]->replaceFirstTag(
        "computeHeight", std::to_string(static_cast<int>(_posDimTypes.heightType)));
    circle_fill_builders[0]->replaceFirstTag("isFillPass", "1");
    BaseMark::_setKeyInShaderBuilder(*circle_fill_builders[0]);
    BaseMark::_setColorConvertSubroutines(*circle_fill_builders[0], _fillColor);

    // fragment shader
    circle_fill_builders[1]->replaceFirstTag("isFillPass", "1");

    // subroutines
    _buildSubroutineBindings(*circle_fill_builders[0], _usedFillPropsConst);
    _buildSubroutineBindings(*circle_fill_builders[1], _usedFillPropsConst);

    if (requires_non_circle_shaders) {
      // TODO(scb) this is inefficient, but this Mark is the only place we try something
      // like this, and in the grand scheme it's not going to be measurable
      geom_fill_builders = shader_mgr.cloneBuilderVector(circle_fill_builders);
      geom_fill_builders[0]->replaceFirstTag("isCircle", "0");
      geom_fill_builders[1]->replaceFirstTag("isCircle", "0");
      _buildShaders(geom_fill_builders, _usedFillPropsConst);
    }

    if (requires_circle_shaders) {
      circle_fill_builders[0]->replaceFirstTag("isCircle", "1");
      circle_fill_builders[1]->replaceFirstTag("isCircle", "1");
      _buildShaders(circle_fill_builders, _usedFillPropsConst);
    }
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
    }

    // requires non-circle shaders (stroke is geometry shader driven)
    if (requires_non_circle_shaders) {
      stroke_vert_builder->replaceFirstTag("isCircle", "0");
      auto stroke_geom_builder = shader_mgr.createBuilder("Marks/lineTemplate.geom");
      stroke_geom_builder->replaceFirstTag("doStrokeAccum", "0");
      auto stroke_frag_builder = shader_mgr.createBuilder("Marks/lineTemplate.frag");
      geom_stroke_builders.push_back(std::move(stroke_vert_builder));
      geom_stroke_builders.push_back(std::move(stroke_frag_builder));
      geom_stroke_builders.push_back(std::move(stroke_geom_builder));

      _buildShaders(geom_stroke_builders, _usedStrokePropsConst);
    }
  }

  // NOTES: There are 4 possible combinations of stroke shaders:
  //  1 - no stroke, therefore no stroke shaders at all
  //  2 - circle only. strokeMaterials will be size 1 and it will be a circle shader
  //      with `shapeu` vertex attribute.
  //  3 - only shapes other than circle. strokeMaterials will be size 1 and it will be
  //      the geometry shader based stroke shader and will not have a `shapeu` attribute
  //  4 - both circle and non-circle shapes supported (shape is scale driven). In this
  //      case strokeMaterials will be size 2, the first shader will be the circle
  //      shader and have a `shapeu` vertex attribute, the second shader will be the
  //      shader that generates geometry for all the other symbol shapes

  _ctx.clearMarkShaders(*this);
  if (is_static_shape) {
    if (do_fill) {
      _ctx.buildMarkShaders(*this,
                            MarkGpuResourceSlot::kFill,
                            requires_circle_shaders ? "SymbolMark (old) Circle Fill"
                                                    : "SymbolMark (old) Geom Fill",
                            requires_circle_shaders ? std::move(circle_fill_builders)
                                                    : std::move(geom_fill_builders));
    }
    if (do_stroke) {
      _ctx.buildMarkShaders(*this,
                            MarkGpuResourceSlot::kStroke,
                            requires_circle_shaders ? "SymbolMark (old) Circle Stroke"
                                                    : "SymbolMark (old) Geom Stroke",
                            requires_circle_shaders ? std::move(circle_stroke_builders)
                                                    : std::move(geom_stroke_builders));
    }
  } else {
    if (do_fill) {
      _ctx.buildMarkShaders(*this,
                            MarkGpuResourceSlot::kFill,
                            "SymbolMark (old) Circle Fill",
                            std::move(circle_fill_builders));
      _ctx.buildMarkShaders(*this,
                            MarkGpuResourceSlot::kFill,
                            "SymbolMark (old) Geom Fill",
                            std::move(geom_fill_builders));
    }
    if (do_stroke) {
      _ctx.buildMarkShaders(*this,
                            MarkGpuResourceSlot::kStroke,
                            "SymbolMark (old) Circle Stroke",
                            std::move(circle_stroke_builders));
      _ctx.buildMarkShaders(*this,
                            MarkGpuResourceSlot::kStroke,
                            "SymbolMark (old) Geom Stroke",
                            std::move(geom_stroke_builders));
    }
  }

  _shaderDirty = false;

  // set the props dirty to force a rebind with the new shader
  setPropsDirty();
}

void SymbolMark::_buildPipelineDescriptors() {
  //
  // just one shared PD for now
  //

  if (!_pipelineDescriptor) {
    _pipelineDescriptor = std::make_unique<gfx::PipelineDescriptor>();
    CHECK(_pipelineDescriptor);
  }

  _pipelineDescriptor->setEnableMultisample(!hasAccumulator());
  _pipelineDescriptor->setEnableDepthTest(true);
  _pipelineDescriptor->setDepthFunc(gfx::DepthFunc::kGreaterOrEqual);
}

void SymbolMark::_buildPipelines(PerGpuData& perGpuData) {
  perGpuData.destroyPipelines();
  perGpuData.pipelines.resize(4);

  //
  // fill pipelines
  //

  if (!perGpuData.fillMaterials.empty()) {
    CHECK(!perGpuData.fillPrimitiveAssemblies.empty());

    // fill 0
    perGpuData.pipelines[kFill0] = perGpuData.getResourceManager().createPipeline(
        "LegacySymbol Fill 0",
        _pipelineDescriptor.get(),
        perGpuData.fillMaterials[0].get(),
        perGpuData.fillPrimitiveAssemblies[0].get());

    if (!isEnumExplicitlyDefined(_shape, perGpuData.getGpuId())) {
      CHECK(perGpuData.fillMaterials.size() == 2 &&
            perGpuData.fillPrimitiveAssemblies.size() == 2);

      // fill 1
      perGpuData.pipelines[kFill1] = perGpuData.getResourceManager().createPipeline(
          "LegacySymbol Fill 1",
          _pipelineDescriptor.get(),
          perGpuData.fillMaterials[1].get(),
          perGpuData.fillPrimitiveAssemblies[1].get());
    }
  }

  //
  // stroke pipelines
  //

  if (!perGpuData.strokeMaterials.empty()) {
    CHECK(!perGpuData.strokePrimitiveAssemblies.empty());

    // stroke 0
    perGpuData.pipelines[kStroke0] = perGpuData.getResourceManager().createPipeline(
        "LegacySymbol Stroke 0",
        _pipelineDescriptor.get(),
        perGpuData.fillMaterials[0].get(),
        perGpuData.fillPrimitiveAssemblies[0].get());

    if (!isEnumExplicitlyDefined(_shape, perGpuData.getGpuId())) {
      CHECK(perGpuData.strokeMaterials.size() == 2 &&
            perGpuData.strokePrimitiveAssemblies.size() == 2);

      // stroke 1
      perGpuData.pipelines[kStroke1] = perGpuData.getResourceManager().createPipeline(
          "LegacySymbol Stroke 1",
          _pipelineDescriptor.get(),
          perGpuData.strokeMaterials[1].get(),
          perGpuData.strokePrimitiveAssemblies[1].get());
    }
  }
}

void SymbolMark::_buildFillPrimitiveAssemblies(PerGpuData& gpuData) {
  CHECK(!gpuData.fillMaterials.empty());
  VboLayoutAttrToShaderAttrMap attrMap, instancedAttrMap;
  auto& rsrcMgr = gpuData.getResourceManager();
  auto gpuId = gpuData.getGpuId();

  buildInstancedGeomData(rsrcMgr,
                         gpuData.instancedGeomVboPtr,
                         gpuData.instancedGeomIboPtr,
                         geomFillData,
                         geomStrokeData);

  auto vbo = static_cast<GfxDriver::VertexBuffer*>(gpuData.instancedGeomVboPtr.get());
  CHECK(vbo);
  CHECK(vbo->getLayoutManager().getNumBufferLayouts() == 1);

  int cnt = 0;
  int vboSize = 0;
  int itrSize = 0;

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
  gpuData.fillPrimitiveAssemblies.resize(gpuData.fillMaterials.size());

  if (gpuData.fillMaterials.size() == 1) {
    // using the vertex attribute to identify the circle shader
    if (gpuData.fillMaterials[0]->hasVertexAttribute("shapeu")) {
      instancedAttrMap = {
          {{vbo, vbo->getLayoutManager().getBufferLayoutAtIndex(0)},
           {{"x", "shapeposx"}, {"y", "shapeposy"}, {"u", "shapeu"}, {"v", "shapev"}}}};
    } else {
      instancedAttrMap = {{{vbo, vbo->getLayoutManager().getBufferLayoutAtIndex(0)},
                           {{"x", "shapeposx"}, {"y", "shapeposy"}}}};
    }

    gpuData.fillPrimitiveAssemblies[0] =
        gpuData.getResourceManager().createPrimitiveAssembly(
            "SymbolMark (Fill 0)",
            gfx::PrimitiveTopology::kTriangleList,
            *gpuData.fillMaterials[0],
            instancedAttrMap,
            attrMap,
            1,
            static_cast<GfxDriver::IndexBuffer*>(gpuData.instancedGeomIboPtr.get()));
  } else if (gpuData.fillMaterials.size() > 1) {
    CHECK(gpuData.fillMaterials.size() == 2);
    // The circle will be the first shader
    instancedAttrMap = {
        {{vbo, vbo->getLayoutManager().getBufferLayoutAtIndex(0)},
         {{"x", "shapeposx"}, {"y", "shapeposy"}, {"u", "shapeu"}, {"v", "shapev"}}}};
    gpuData.fillPrimitiveAssemblies[0] =
        gpuData.getResourceManager().createPrimitiveAssembly(
            "SymbolMark (Fill 0)",
            gfx::PrimitiveTopology::kTriangleList,
            *gpuData.fillMaterials[0],
            instancedAttrMap,
            attrMap,
            1,
            static_cast<GfxDriver::IndexBuffer*>(gpuData.instancedGeomIboPtr.get()));

    instancedAttrMap = {{{vbo, vbo->getLayoutManager().getBufferLayoutAtIndex(0)},
                         {{"x", "shapeposx"}, {"y", "shapeposy"}}}};
    for (size_t i = 1; i < gpuData.fillMaterials.size(); ++i) {
      gpuData.fillPrimitiveAssemblies[i] =
          gpuData.getResourceManager().createPrimitiveAssembly(
              "SymbolMark (Fill " + std::to_string(i) + ")",
              gfx::PrimitiveTopology::kTriangleList,
              *gpuData.fillMaterials[i],
              instancedAttrMap,
              attrMap,
              1,
              static_cast<GfxDriver::IndexBuffer*>(gpuData.instancedGeomIboPtr.get()));
    }
  }

  CHECK(!gpuData.fillPrimitiveAssemblies.empty());
}

// NOTES: There are 4 possible combinations of stroke shaders:
//  1 - no stroke, therefore no stroke shaders at all
//  2 - circle only. strokeMaterials will be size 1 and it will be a circle shader
//      with `shapeu` vertex attribute.
//  3 - only shapes other than circle. strokeMaterials will be size 1 and it will be
//      the geometry shader based stroke shader and will not have a `shapeu` attribute
//  4 - both circle and non-circle shapes supported (shape is scale driven). In this
//      case strokeMaterials will be size 2, the first shader will be the circle
//      shader and have a `shapeu` vertex attribute, the second shader will be the
//      shader that generates geometry for all the other symbol shapes

void SymbolMark::_buildStrokePrimitiveAssemblies(PerGpuData& gpuData) {
  CHECK(!gpuData.strokeMaterials.empty());
  VboLayoutAttrToShaderAttrMap attrMap, instancedAttrMap;
  auto& rsrcMgr = gpuData.getResourceManager();
  auto gpuId = gpuData.getGpuId();

  buildInstancedGeomData(rsrcMgr,
                         gpuData.instancedGeomVboPtr,
                         gpuData.instancedGeomIboPtr,
                         geomFillData,
                         geomStrokeData);

  auto ibo = static_cast<GfxDriver::IndexBuffer*>(gpuData.instancedGeomIboPtr.get());
  auto vbo = static_cast<GfxDriver::VertexBuffer*>(gpuData.instancedGeomVboPtr.get());
  CHECK(vbo);
  CHECK(vbo->getLayoutManager().getNumBufferLayouts() == 1);
  instancedAttrMap = {
      {{vbo, vbo->getLayoutManager().getBufferLayoutAtIndex(0)},
       {{"x", "shapeposx"}, {"y", "shapeposy"}, {"u", "shapeu"}, {"v", "shapev"}}}};

  int cnt = 0;
  int vboSize = 0;
  int itrSize = 0;

  for (auto& itr : _propBufLocState.vboProps) {
    if (!gpuData.strokeMaterials[0]->hasVertexAttribute(itr->getName())) {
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

  gpuData.strokePrimitiveAssemblies.clear();
  gpuData.strokePrimitiveAssemblies.resize(gpuData.strokeMaterials.size());

  CHECK_LE(gpuData.strokeMaterials.size(), 2u);

  if (gpuData.strokeMaterials.size() == 1) {
    // is this a circle (this is fragile)
    if (gpuData.strokeMaterials[0]->hasVertexAttribute("shapeu")) {
      instancedAttrMap = {
          {{vbo, vbo->getLayoutManager().getBufferLayoutAtIndex(0)},
           {{"x", "shapeposx"}, {"y", "shapeposy"}, {"u", "shapeu"}, {"v", "shapev"}}}};
      gpuData.strokePrimitiveAssemblies[0] =
          gpuData.getResourceManager().createPrimitiveAssembly(
              "SymbolMark (Stroke 0)",
              gfx::PrimitiveTopology::kTriangleList,
              *gpuData.strokeMaterials[0],
              instancedAttrMap,
              attrMap,
              1,
              ibo);
    } else {
      instancedAttrMap = {{{vbo, vbo->getLayoutManager().getBufferLayoutAtIndex(0)},
                           {{"x", "shapeposx"}, {"y", "shapeposy"}}}};
      gpuData.strokePrimitiveAssemblies[0] =
          gpuData.getResourceManager().createPrimitiveAssembly(
              "SymbolMark (Stroke 0)",
              gfx::PrimitiveTopology::kLineStripAdjacency,
              *gpuData.strokeMaterials[0],
              instancedAttrMap,
              attrMap,
              1);
    }
  } else if (gpuData.strokeMaterials.size() == 2) {
    // The circle will be the first shader
    instancedAttrMap = {
        {{vbo, vbo->getLayoutManager().getBufferLayoutAtIndex(0)},
         {{"x", "shapeposx"}, {"y", "shapeposy"}, {"u", "shapeu"}, {"v", "shapev"}}}};
    gpuData.strokePrimitiveAssemblies[0] =
        gpuData.getResourceManager().createPrimitiveAssembly(
            "SymbolMark (Stroke 0)",
            gfx::PrimitiveTopology::kTriangleList,
            *gpuData.strokeMaterials[0],
            instancedAttrMap,
            attrMap,
            1,
            ibo);

    instancedAttrMap = {{{vbo, vbo->getLayoutManager().getBufferLayoutAtIndex(0)},
                         {{"x", "shapeposx"}, {"y", "shapeposy"}}}};
    gpuData.strokePrimitiveAssemblies[1] =
        gpuData.getResourceManager().createPrimitiveAssembly(
            "SymbolMark (Stroke 1)",
            gfx::PrimitiveTopology::kLineStripAdjacency,
            *gpuData.strokeMaterials[1],
            instancedAttrMap,
            attrMap,
            1);
  }
  CHECK(!gpuData.strokePrimitiveAssemblies.empty());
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

void SymbolMark::_setUniformAttributes(const BaseRenderPropertyConstSet& props,
                                       GfxDriver::Material& activeMaterial) {
  RENDER_LOG_SCOPE();
  BaseMark::_bindKeyPropUniformAttributes(activeMaterial);
  for (auto prop : _propBufLocState.vboProps) {
    if ((props.find(prop) != props.end() &&
         activeMaterial.hasVertexAttribute(prop->getName())) ||
        prop->hasAccumulatorScale()) {
      const auto& scaleRefPtr = prop->getScaleReference();
      if (scaleRefPtr != nullptr) {
        scaleRefPtr->bindUniforms(activeMaterial, "_" + prop->getName());
      }
    }
  }

  for (auto prop : _propBufLocState.uniformProps) {
    if ((props.find(prop) != props.end() &&
         activeMaterial.hasUniformAttribute(prop->getName())) ||
        prop->hasAccumulatorScale()) {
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
  BaseMark::_setProjectionUniformAttributes(activeMaterial);

  float pivotx = (_posDimTypes.xType == CoordinateType::CENTER ? 0.0f : 0.5f);
  float pivoty = (_posDimTypes.yType == CoordinateType::CENTER ? 0.0f : 0.5f);

  activeMaterial.setUniformAttribute("uViewProjMatrix",
                                     _ctx.getViewProjMatrix().getDataArrayRef());
  activeMaterial.setUniformAttribute("uPivotx", pivotx);
  activeMaterial.setUniformAttribute("uPivoty", pivoty);
  if (!_angle.isDataDriven()) {
    float angle = -_angle.getUniformValue();
    if (_angleUnit.getUniformValue() == static_cast<int>(AngleUnit::kDegrees)) {
      angle = angle * 3.14159265359f / 180.0f;
    }
    activeMaterial.setUniformAttribute("uSinAngle", std::sin(angle));
    activeMaterial.setUniformAttribute("uCosAngle", std::cos(angle));
  }
  if (hasProjection()) {
    activeMaterial.setViewportAttributes(0, 0, _ctx.getWidth(), _ctx.getHeight());
  }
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

void SymbolMark::_setUniformAttributes(PerGpuData& gpuData) {
  // now draw symbols, starting with fill
  auto gpuId = gpuData.getGpuId();
  if (gpuData.pipelines[kFill0]) {
    auto& mat0 = gpuData.fillMaterials[0];
    auto& pa0 = gpuData.fillPrimitiveAssemblies[0];

    _setUniformAttributes(_usedFillPropsConst, *mat0);

    auto numInstances = pa0->numInstances();
    mat0->setUniformAttribute("totalNumInstances",
                              std::max(static_cast<int>(numInstances) - 1, 1));
    if (isEnumExplicitlyDefined(_shape, gpuId)) {
      auto idx = _shape.getUniformValue();
      mat0->setUniformAttribute("currShapeType", idx);
    } else {
      const auto circleIdx = static_cast<int>(SymbolShapeType::CIRCLE);
      mat0->setUniformAttribute("currShapeType", circleIdx);

      auto& mat1 = gpuData.fillMaterials[1];
      auto& pa1 = gpuData.fillPrimitiveAssemblies[1];

      if (hasProjection()) {
        mat1->setViewportAttributes(0, 0, _ctx.getWidth(), _ctx.getHeight());
      }

      _setUniformAttributes(_usedFillPropsConst, *mat1);
      numInstances = pa1->numInstances();
      mat1->setUniformAttribute("totalNumInstances",
                                std::max(static_cast<int>(numInstances) - 1, 1));
    }
  }

  if (gpuData.pipelines[kStroke0]) {
    auto& mat0 = gpuData.strokeMaterials[0];
    auto& pa0 = gpuData.strokePrimitiveAssemblies[0];
    _setUniformAttributes(_usedStrokePropsConst, *mat0);
    const auto numInstances = pa0->numInstances();
    mat0->setUniformAttribute("totalNumInstances",
                              std::max(static_cast<int>(numInstances) - 1, 1));

    if (isEnumExplicitlyDefined(_shape, gpuId)) {
      auto idx = _shape.getUniformValue();
      mat0->setUniformAttribute("currShapeType", idx);

      if (idx != static_cast<int>(SymbolShapeType::CIRCLE)) {
        mat0->setViewportAttributes(0, 0, _ctx.getWidth(), _ctx.getHeight());
      }
    } else {
      const auto circleIdx = static_cast<int>(SymbolShapeType::CIRCLE);
      mat0->setUniformAttribute("currShapeType", circleIdx);

      auto& mat1 = gpuData.strokeMaterials[1];
      auto& pa1 = gpuData.strokePrimitiveAssemblies[1];

      _setUniformAttributes(_usedStrokePropsConst, *mat1);
      const auto numInstances = pa1->numInstances();
      mat1->setUniformAttribute("totalNumInstances",
                                std::max(static_cast<int>(numInstances) - 1, 1));

      mat1->setViewportAttributes(0, 0, _ctx.getWidth(), _ctx.getHeight());
    }
  }
}

bool SymbolMark::draw(const GfxDriver::DeviceContext& deviceContext,
                      const PerGpuData& markGpuData,
                      GfxDriver::Framebuffer& framebuffer) {
  RENDER_LOG_SCOPE_P(deviceContext.getGpuId());

  static constexpr std::string_view kCurrShapeTypeName{"currShapeType"};

  // NOTE: shader should have been updated before calling this
  deviceContext.clearDepthAttachmentToZero();

  auto const& root_gpu_data = markGpuData.getRootPerGpuData();
  auto& cmd_list = root_gpu_data.getCommandList();
  auto& render_pass =
      root_gpu_data.getCommonRenderPass(CommonRenderPassType::kAllAttachments);

  auto const* instanced_ibo =
      static_cast<GfxDriver::IndexBuffer*>(markGpuData.instancedGeomIboPtr.get());
  auto const* instanced_vbo =
      static_cast<GfxDriver::VertexBuffer*>(markGpuData.instancedGeomVboPtr.get());

  // now draw symbols, starting with fill
  if (markGpuData.pipelines[kFill0]) {
    auto& pa0 = markGpuData.fillPrimitiveAssemblies[0];
    auto numInstances = pa0->numInstances();

    cmd_list.beginRenderPass(render_pass, framebuffer, false);

    if (isEnumExplicitlyDefined(_shape, deviceContext.getGpuId())) {
      auto idx = _shape.getUniformValue();
      cmd_list.drawIndexed(*markGpuData.pipelines[kFill0],
                           *instanced_vbo,
                           *instanced_ibo,
                           geomFillData[idx].count,
                           geomFillData[idx].firstIndex,
                           numInstances);
    } else {
      const auto circleIdx = static_cast<int>(SymbolShapeType::CIRCLE);
      cmd_list.drawIndexed(*markGpuData.pipelines[kFill0],
                           *instanced_vbo,
                           *instanced_ibo,
                           geomFillData[circleIdx].count,
                           geomFillData[circleIdx].firstIndex,
                           numInstances);

      auto& mat1 = *markGpuData.fillMaterials[1];
      auto num_instances = markGpuData.fillPrimitiveAssemblies[1]->numInstances();

      auto& pipeline = *markGpuData.pipelines[kFill1];
      for (int i = 0; i < static_cast<int>(SymbolShapeType::MAX_SHAPE_TYPE); ++i) {
        if (i == circleIdx) {
          continue;
        }
        // TODO(scb) use push constant [BE-5366]
        cmd_list.setIntUniformAttribute(mat1, kCurrShapeTypeName, i);
        cmd_list.drawIndexed(pipeline,
                             *instanced_vbo,
                             *instanced_ibo,
                             geomFillData[i].count,
                             geomFillData[i].firstIndex,
                             num_instances);
      }
    }
    cmd_list.endRenderPass().flush();
  }

  // now draw outlines
  if (markGpuData.pipelines[kStroke0]) {
    const auto numInstances = markGpuData.strokePrimitiveAssemblies[0]->numInstances();

    cmd_list.beginRenderPass(render_pass, framebuffer, false);

    if (isEnumExplicitlyDefined(_shape, deviceContext.getGpuId())) {
      auto idx = _shape.getUniformValue();

      if (idx == static_cast<int>(SymbolShapeType::CIRCLE)) {
        cmd_list.drawIndexed(*markGpuData.pipelines[kStroke0],
                             *instanced_vbo,
                             *instanced_ibo,
                             geomFillData[idx].count,
                             geomFillData[idx].firstIndex,
                             numInstances);
      } else {
        cmd_list.drawIndexed(*markGpuData.pipelines[kStroke0],
                             *instanced_vbo,
                             *instanced_ibo,
                             geomStrokeData[idx].count,
                             geomStrokeData[idx].firstIndex,
                             numInstances);
      }
    } else {
      // TODO(croot): if a scale is being used, just traverse the shapes that are actually
      // used in the scale.

      // TODO(croot): do a pre-compute pass that will A) compute all the scales first to
      // avoid duplicating efforts in multiple passes and B) possibly sort by shape type
      // and draw instanced vertex buffers for each sorted shape (with associated instance
      // count). The latter sort and possibly shape counts could be done in sql if we had
      // a structured API

      // do circle first, it's rendered differently than the rest, so it uses a different
      // shader. Circle shader will be the first one in the extra list
      const auto circleIdx = static_cast<int>(SymbolShapeType::CIRCLE);

      cmd_list.drawIndexed(*markGpuData.pipelines[kStroke0],
                           *instanced_vbo,
                           *instanced_ibo,
                           geomFillData[circleIdx].count,
                           geomFillData[circleIdx].firstIndex,
                           numInstances);

      auto& mat1 = *markGpuData.strokeMaterials[1];

      const auto numInstances = markGpuData.strokePrimitiveAssemblies[1]->numInstances();
      for (int i = 0; i < static_cast<int>(SymbolShapeType::MAX_SHAPE_TYPE); ++i) {
        if (i == circleIdx) {
          continue;
        }
        // TODO(scb) use push constant [BE-5366]
        cmd_list.setIntUniformAttribute(mat1, kCurrShapeTypeName, i);

        cmd_list.drawIndexed(*markGpuData.pipelines[kStroke1],
                             *instanced_vbo,
                             *instanced_ibo,
                             geomStrokeData[i].count,
                             geomStrokeData[i].firstIndex,
                             numInstances);
      }
    }

    cmd_list.endRenderPass().flush();
  }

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
