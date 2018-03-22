#include "SymbolMark.h"
#include "shaders/symbolTemplate_vert.h"
#include "shaders/symbolTemplate_frag.h"
#include "shaders/lineTemplate_geom.h"
#include "shaders/lineTemplate_frag.h"
#include "../Utils/ShaderUtils.h"
#include "../Projections/Projection.h"

#include <Rendering/Renderer/GL/GLResourceManager.h>
#include <Shared/scope.h>
#include <boost/algorithm/string/find.hpp>

using namespace gl;

namespace QueryRenderer {

using ::Rendering::GL::GLRenderer;
using ::Rendering::GL::GLResourceManagerShPtr;
using ::Rendering::GL::Resources::GLShader;
using ::Rendering::GL::Resources::GLInterleavedBufferLayout;
using ::Rendering::GL::Resources::GLInterleavedBufferLayoutShPtr;
using ::Rendering::GL::Resources::GLVertexBuffer;
using ::Rendering::GL::Resources::VboLayoutAttrToShaderAttrMap;
using rapidjson::Value;

static bool isEnumExplicitlyDefined(const EnumRenderProperty& enumProp, int gpuId = -1) {
  if (gpuId >= 0) {
    return !enumProp.usesScaleConfig() && !enumProp.hasVboPtr(gpuId) && !enumProp.hasSsboPtr(gpuId);
  } else {
    return !enumProp.usesScaleConfig() && !enumProp.hasVboPtr() && !enumProp.hasSsboPtr();
  }
}

static void buildInstancedGeomData(::Rendering::GL::GLRenderer* renderer,
                                   ::Rendering::GL::GLResourceManagerShPtr& rsrcMgr,
                                   ::Rendering::GL::Resources::GLVertexBufferShPtr& instancedGeomVboPtr,
                                   ::Rendering::GL::Resources::GLIndexBufferShPtr& instancedGeomIboPtr,
                                   std::vector<::Rendering::GL::Resources::IndirectDrawIndexData>& geomFillData,
                                   std::vector<::Rendering::GL::Resources::IndirectDrawVertexData>& geomStrokeData) {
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

    if (!geomFillData.size()) {
      geomFillData = {{6, 0}, {6, 6}, {18, 12}, {6, 30}, {3, 36}, {3, 39}, {3, 42}, {3, 45}, {12, 48}, {12, 60}};
      geomStrokeData = {{4, 0}, {7, 4}, {15, 11}, {7, 26}, {6, 33}, {6, 39}, {6, 45}, {6, 51}, {9, 57}, {9, 66}};
    }
    GLInterleavedBufferLayoutShPtr rectLayoutPtr(new GLInterleavedBufferLayout(renderer->getSupportedExtensions()));
    rectLayoutPtr->addAttribute<float>("x");
    rectLayoutPtr->addAttribute<float>("y");
    rectLayoutPtr->addAttribute<float>("u");
    rectLayoutPtr->addAttribute<float>("v");
    instancedGeomVboPtr = rsrcMgr->createVertexBuffer(rectData, rectLayoutPtr);
    instancedGeomIboPtr = rsrcMgr->createIndexBuffer(rectIbo);
  }
}

static SymbolMark::CoordDimensionTypes getPosAndDimensionTypes(const rapidjson::Pointer& xJsonPath,
                                                               const rapidjson::Pointer& x2JsonPath,
                                                               const rapidjson::Pointer& xcJsonPath,
                                                               const rapidjson::Pointer& yJsonPath,
                                                               const rapidjson::Pointer& y2JsonPath,
                                                               const rapidjson::Pointer& ycJsonPath) {
  SymbolMark::CoordinateType x(SymbolMark::CoordinateType::PRIMARY), y(SymbolMark::CoordinateType::PRIMARY);
  SymbolMark::DimensionType width(SymbolMark::DimensionType::VALUE), height(SymbolMark::DimensionType::VALUE);
  if (!xJsonPath.GetTokenCount()) {
    if (x2JsonPath.GetTokenCount()) {
      x = SymbolMark::CoordinateType::SECONDARY;
    } else if (xcJsonPath.GetTokenCount()) {
      x = SymbolMark::CoordinateType::CENTER;
    }
  } else if (x2JsonPath.GetTokenCount()) {
    width = SymbolMark::DimensionType::COORDS;
  }

  if (!yJsonPath.GetTokenCount()) {
    if (y2JsonPath.GetTokenCount()) {
      y = SymbolMark::CoordinateType::SECONDARY;
    } else if (ycJsonPath.GetTokenCount()) {
      y = SymbolMark::CoordinateType::CENTER;
    }
  } else if (y2JsonPath.GetTokenCount()) {
    height = SymbolMark::DimensionType::COORDS;
  }

  return {x, y, width, height};
}

struct SymbolMarkProjectionPolicy {
  static void UpdateShader(std::string& markShaderSrc,
                           const ProjectionShaderShPtr& xProjectionShaderSrcPtr,
                           const ProjectionShaderShPtr& yProjectionShaderSrcPtr) {
    auto declFuncRange =
        ShaderUtils::getGLSLFunctionBounds(markShaderSrc, std::string(SymbolMarkProjectionPolicy::DeclFuncNameStr));
    auto yDeclStr = xProjectionShaderSrcPtr->getDecl();
    markShaderSrc.insert(declFuncRange.begin(), yDeclStr.begin(), yDeclStr.end());

    auto xDeclStr = yProjectionShaderSrcPtr->getDecl();
    markShaderSrc.insert(declFuncRange.begin(), xDeclStr.begin(), xDeclStr.end());

    Projection::updateShaderFunction(markShaderSrc, "projectx", "inTx", xProjectionShaderSrcPtr);
    Projection::updateShaderFunction(markShaderSrc, "projecty", "inTy", yProjectionShaderSrcPtr);

    Projection::updateShaderFunction(markShaderSrc, "projectx2", "inTx2", xProjectionShaderSrcPtr);
    Projection::updateShaderFunction(markShaderSrc, "projecty2", "inTy2", yProjectionShaderSrcPtr);

    Projection::updateShaderFunction(markShaderSrc, "projectxc", "inTxc", xProjectionShaderSrcPtr);
    Projection::updateShaderFunction(markShaderSrc, "projectyc", "inTyc", yProjectionShaderSrcPtr);
  }

  static constexpr char DeclFuncNameStr[] = "projectx";
};
constexpr char SymbolMarkProjectionPolicy::DeclFuncNameStr[];

std::vector<::Rendering::GL::Resources::IndirectDrawIndexData> SymbolMark::geomFillData = {};
std::vector<::Rendering::GL::Resources::IndirectDrawVertexData> SymbolMark::geomStrokeData = {};

SymbolMark::SymbolMark(const Value& obj, const rapidjson::Pointer& objPath, const QueryRendererContextShPtr& ctx)
    : BaseMark(GeomType::SYMBOLS, ctx, obj, objPath, QueryDataTableBaseType::BASIC_VBO, false),
      shape(this,
            "shape",
            QueryDataType::SYMBOL_SHAPE_ENUM,
            ctx,
            true,
            true,
            false,
            convertStringToSymbolShapeEnum),  // lineJoin, do not support scales at first
      x(this, "x", ctx),
      x2(this, "x2", ctx),
      xc(this, "xc", ctx),
      y(this, "y", ctx),
      y2(this, "y2", ctx),
      yc(this, "yc", ctx),
      width(this, "width", ctx),
      height(this, "height", ctx),

      // TODO(croot): let's log a warning and continue onwards if
      // hit testing is asked for, but the input sql data doesn't
      // have an id.
      id(this, "id", ctx, false),
      opacity(this, "opacity", ctx),
      fillColor(this, "fillColor", ctx),
      fillOpacity(this, "fillOpacity", ctx),
      strokeColor(this, "strokeColor", ctx, true, false),
      strokeWidth(this, "strokeWidth", ctx),
      strokeOpacity(this, "strokeOpacity", ctx),
      lineJoin(this,
               "lineJoin",
               QueryDataType::LINE_JOIN_ENUM,
               ctx,
               false,
               true,
               false,
               convertStringToLineJoinEnum),  // lineJoin, do not support scales at first
      miterLimit(this, "miterLimit", ctx, false),
      _posDimTypes({CoordinateType::PRIMARY, CoordinateType::PRIMARY, DimensionType::VALUE, DimensionType::VALUE}),
      _fillProps({&shape, &x, &x2, &xc, &y, &y2, &yc, &width, &height, &opacity, &fillColor, &fillOpacity}),
      _strokeProps({&shape,
                    &x,
                    &x2,
                    &xc,
                    &y,
                    &y2,
                    &yc,
                    &width,
                    &height,
                    &opacity,
                    &strokeColor,
                    &strokeWidth,
                    &strokeOpacity,
                    &lineJoin,
                    &miterLimit}) {
  if (_ctx->doHitTest()) {
    _fillProps.insert(&id);
    _strokeProps.insert(&id);
  }

  _initPropertiesFromJSONObj(obj, objPath, true, true);
  _initGpuResources(_ctx.get(), true);
  _jsonPath = objPath;
  _updateShader();
}

SymbolMark::~SymbolMark() {}

std::set<const BaseRenderProperty*> SymbolMark::_getUsedProps() const {
  std::set<const BaseRenderProperty*> rtn = {&shape,
                                             &x,
                                             &x2,
                                             &xc,
                                             &y,
                                             &y2,
                                             &yc,
                                             &width,
                                             &height,
                                             &opacity,
                                             &fillColor,
                                             &fillOpacity,
                                             &strokeColor,
                                             &strokeWidth,
                                             &strokeOpacity,
                                             &lineJoin,
                                             &miterLimit};  // TODO(croot) add z
  if (_ctx->doHitTest()) {
    rtn.insert(&id);
  }
  return rtn;
}

void SymbolMark::_initPropertiesFromJSONObj(const Value& obj,
                                            const rapidjson::Pointer& objPath,
                                            const bool dataChanged,
                                            const bool init) {
  // TODO(croot): move "properties" to a static const somewhere
  std::string propertiesProp = "properties";

  Value::ConstMemberIterator mitr;

  RUNTIME_EX_ASSERT((mitr = obj.FindMember(propertiesProp.c_str())) != obj.MemberEnd(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getUserWidgetIds(), obj, "mark objects must have a \"properties\" property."));

  const Value& propObj = mitr->value;

  auto prevPath = _propertiesJsonPath;
  _propertiesJsonPath = objPath.Append(propertiesProp.c_str(), propertiesProp.length());
  if (!_ctx->isJSONCacheUpToDate(prevPath, propObj) || dataChanged || init) {
    _propertiesJsonPath = objPath.Append(propertiesProp.c_str(), propertiesProp.length());

    RUNTIME_EX_ASSERT(
        propObj.IsObject(),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(), propObj, "The \"properties\" property of marks must be a json object."));

    const auto objNumCheck = BaseMark::validateNumPropFunc(*this);
    const auto objColorCheck = BaseMark::validateColorPropFunc(*this);
    const auto objEnumCheck = BaseMark::validateEnumPropFunc(*this);
    const auto initPropFunc = std::bind(BaseMark::initPropFromJSONObj,
                                        _ctx,
                                        _dataPtr,
                                        dataChanged,
                                        std::placeholders::_1,
                                        std::placeholders::_2,
                                        std::placeholders::_3,
                                        _propertiesJsonPath,
                                        std::placeholders::_4,
                                        std::placeholders::_5,
                                        std::placeholders::_6,
                                        std::placeholders::_7,
                                        std::placeholders::_8);

    const auto preIsStaticShape = isEnumExplicitlyDefined(shape);
    auto preShape = static_cast<int>(SymbolShapeType::CIRCLE);
    if (preIsStaticShape) {
      preShape = shape.getUniformValue();
    }
    initPropFunc(propObj,
                 &shape,
                 _shapeJsonPath,
                 [this](const std::string& propName, const Value& jsonval) {
                   RUNTIME_EX_ASSERT(
                       jsonval.IsObject() || jsonval.IsInt() || jsonval.IsUint64() || jsonval.IsString(),
                       RapidJSONUtils::getJsonParseErrorStr(_ctx->getUserWidgetIds(),
                                                            jsonval,
                                                            "\"" + propName + "\" symbol mark property must be a "
                                                                              "scale/data references or an enum "
                                                                              "value (i.e. an int or a string)"));
                 },
                 nullptr,
                 nullptr,
                 nullptr,
                 [this](const Value&) {
                   // set default shape to "square"
                   shape.initializeValue(static_cast<int>(SymbolShapeType::SQUARE));
                 });

    const auto isCurrStaticShape = isEnumExplicitlyDefined(shape);
    if (preIsStaticShape != isCurrStaticShape) {
      setShaderDirty();
    } else if (isCurrStaticShape) {
      const auto currShape = shape.getUniformValue();
      const auto circleVal = static_cast<int>(SymbolShapeType::CIRCLE);
      if (currShape != preShape && (currShape == circleVal || preShape == circleVal)) {
        setShaderDirty();
      }
    }

    initPropFunc(
        propObj,
        &x,
        _xJsonPath,
        objNumCheck,
        [&](const Value&) {
          initPropFunc(propObj, &x2, _x2JsonPath, objNumCheck, nullptr, nullptr, nullptr, nullptr);
          xc.clearReferences();
          _xcJsonPath = rapidjson::Pointer();
        },
        nullptr,
        nullptr,
        [&](const Value&) {
          initPropFunc(
              propObj,
              &x2,
              _x2JsonPath,
              objNumCheck,
              [&](const Value&) {
                xc.clearReferences();
                _xcJsonPath = rapidjson::Pointer();
              },
              nullptr,
              nullptr,
              [&](const Value&) {
                initPropFunc(
                    propObj, &xc, _xcJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this, &propObj](const Value&) {
                      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getUserWidgetIds(),
                          propObj,
                          "An \"" + x.getName() + "\", \"" + x2.getName() + "\", or \"" + xc.getName() +
                              "\" mark property must exist for symbol marks."));
                    });
              });
        });

    initPropFunc(
        propObj,
        &y,
        _yJsonPath,
        objNumCheck,
        [&](const Value&) {
          initPropFunc(propObj, &y2, _y2JsonPath, objNumCheck, nullptr, nullptr, nullptr, nullptr);
          yc.clearReferences();
          _ycJsonPath = rapidjson::Pointer();
        },
        nullptr,
        nullptr,
        [&](const Value&) {
          initPropFunc(
              propObj,
              &y2,
              _y2JsonPath,
              objNumCheck,
              [&](const Value&) {
                yc.clearReferences();
                _ycJsonPath = rapidjson::Pointer();
              },
              nullptr,
              nullptr,
              [&](const Value&) {
                initPropFunc(
                    propObj, &yc, _ycJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this, &propObj](const Value&) {
                      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getUserWidgetIds(),
                          propObj,
                          "An \"" + y.getName() + "\", \"" + y2.getName() + "\", or \"" + yc.getName() +
                              "\" mark property must exist for symbol marks."));
                    });
              });
        });

    // TODO(croot): handle z

    if (!_xJsonPath.GetTokenCount() || !_x2JsonPath.GetTokenCount()) {
      initPropFunc(
          propObj, &width, _widthJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this, &propObj](const Value&) {
            THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
                _ctx->getUserWidgetIds(),
                propObj,
                "A \"" + width.getName() + "\" mark property must exist for symbol marks if either the \"" +
                    x.getName() + "\" or \"" + x2.getName() + "\" aren't defined."));
          });
    } else {
      _widthJsonPath = rapidjson::Pointer();
    }

    if (!_yJsonPath.GetTokenCount() || !_y2JsonPath.GetTokenCount()) {
      initPropFunc(
          propObj, &height, _heightJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this, &propObj](const Value&) {
            THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
                _ctx->getUserWidgetIds(),
                propObj,
                "A \"" + height.getName() + "\" mark property must exist for symbol marks if either the \"" +
                    y.getName() + "\" or \"" + y2.getName() + "\" aren't defined."));
          });
    } else {
      _heightJsonPath = rapidjson::Pointer();
    }

    auto posDimTypes =
        getPosAndDimensionTypes(_xJsonPath, _x2JsonPath, _xcJsonPath, _yJsonPath, _y2JsonPath, _ycJsonPath);

    if (posDimTypes != _posDimTypes) {
      _posDimTypes = posDimTypes;
      setShaderDirty();
    }

    const bool preDoFill = _doFill();
    const bool preDoStroke = _doStroke();

    initPropFunc(
        propObj, &fillColor, _fillColorJsonPath, objColorCheck, nullptr, nullptr, nullptr, [this](const Value&) {
          fillColor.initializeValue(::Rendering::Colors::ColorUnion(0.0f, 0.0f, 0.0f, 1.0f));
        });

    initPropFunc(propObj, &opacity, _opacityJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this](const Value&) {
      opacity.initializeValue(1.0f);
    });

    initPropFunc(
        propObj, &fillOpacity, _fillOpacityJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this](const Value&) {
          fillOpacity.initializeValue(1.0f);
        });

    // validate the opacities with accumulation rendering
    // opacity/fillOpacity must be a uniform set to 1.0 if accumulation
    // is activated on the fillColor
    // TODO(croot): use opacity as a weight when accumulating
    const auto& fillColorScale = fillColor.getScaleReference();
    RUNTIME_EX_ASSERT(!fillColorScale || fillColorScale->getAccumulatorType() == AccumulatorType::UNDEFINED ||
                          (!opacity.isDataDriven() && opacity.getUniformValue() >= 1.0f &&
                           !fillOpacity.isDataDriven() && fillOpacity.getUniformValue() >= 1.0f),
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getUserWidgetIds(),
                          propObj,
                          "Color property \"" + fillColor.getName() + "\" is referencing an accumulator scale. The \"" +
                              opacity.getName() + "\" and \"" + fillOpacity.getName() +
                              "\" properties need to be explicitly set to 1 (without a scale reference) or removed "
                              "from the vega. Opacities < 1 are currently unsupported with accumulation rendering."));

    if (_doFill() != preDoFill) {
      setShaderDirty();
    }

    initPropFunc(
        propObj, &strokeColor, _strokeColorJsonPath, objColorCheck, nullptr, nullptr, nullptr, [this](const Value&) {
          strokeColor.initializeValue(::Rendering::Colors::ColorUnion(1.0f, 1.0f, 1.0f, 1.0f));
        });

    initPropFunc(
        propObj, &strokeWidth, _strokeWidthJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this](const Value&) {
          strokeWidth.initializeValue(0);
        });

    initPropFunc(
        propObj, &strokeOpacity, _strokeOpacityJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this](const Value&) {
          strokeOpacity.initializeValue(1.0f);
        });

    initPropFunc(propObj, &lineJoin, _lineJoinJsonPath, objEnumCheck, nullptr, nullptr, nullptr, [this](const Value&) {
      lineJoin.initializeValue(static_cast<int>(LineJoinType::MITER));
    });

    initPropFunc(
        propObj, &miterLimit, _miterLimitJsonPath, objNumCheck, nullptr, nullptr, nullptr, [this](const Value&) {
          // set default miterLimit to 10.0
          miterLimit.initializeValue(10.0);
        });

    if (_doStroke() != preDoStroke) {
      setShaderDirty();
    }

    BaseMark::initIdPropertyFromJSONObj(*this, id, _idJsonPath, dataChanged, propObj);

    if (init || dataChanged) {
      _updateProps(_getUsedProps());
    }
  }
}

bool SymbolMark::_doFill() {
  return (fillColor.isDataDriven() || fillColor.getUniformValue().opacity() > 0) &&
         (fillOpacity.isDataDriven() || fillOpacity.getUniformValue() > 0) &&
         (opacity.isDataDriven() || opacity.getUniformValue() > 0);
}

bool SymbolMark::_doStroke() {
  return (strokeWidth.isDataDriven() || strokeWidth.getUniformValue() > 0) &&
         (strokeColor.isDataDriven() || strokeColor.getUniformValue().opacity() > 0) &&
         (strokeOpacity.isDataDriven() || strokeOpacity.getUniformValue() > 0) &&
         (opacity.isDataDriven() || opacity.getUniformValue() > 0);
}

void SymbolMark::_buildShaderSrc(std::vector<std::string>& shaderSrcs,
                                 std::vector<BaseRenderProperty*>& props,
                                 const std::string& ssboName,
                                 const std::string& ssboInstanceName) {
  // update all the types first
  for (auto& prop : props) {
    for (auto& shaderSrc : shaderSrcs) {
      ShaderUtils::setRenderPropertyTypeInShaderSrc(*prop, shaderSrc);
    }
  }

  // TODO(croot): support per vertex colors?
  bool usePerVertColor = false;
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(shaderSrc, "<usePerVertColor>", std::to_string(usePerVertColor));
  }

  // TODO(scb): support per vertex opacity?
  bool usePerVertOpacity = false;
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(shaderSrc, "<usePerVertOpacity>", std::to_string(usePerVertOpacity));
  }

  // TODO(croot): support per vertex widths?
  bool usePerVertWidth = false;
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(shaderSrc, "<usePerVertWidth>", std::to_string(usePerVertWidth));
  }

  // TODO(scb): support per vertex stroke opacity?
  bool usePerVertStrokeOpacity = false;
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(shaderSrc, "<usePerVertStrokeOpacity>", std::to_string(usePerVertStrokeOpacity));
  }

  bool useSSBO = (_ssboProps.size() > 0);
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(shaderSrc, "<useSSBO>", std::to_string(useSSBO));
  }

  for (auto& prop : _vboProps) {
    for (auto& shaderSrc : shaderSrcs) {
      ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(*prop, shaderSrc, false);
    }
  }

  for (auto& prop : _ssboProps) {
    for (auto& shaderSrc : shaderSrcs) {
      ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(*prop, shaderSrc, false);
    }
  }

  for (auto& prop : _uniformProps) {
    for (auto& shaderSrc : shaderSrcs) {
      ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(*prop, shaderSrc, true);
    }
  }

  bool useUniformId = true;
  bool usePerVertId = false;

  if (_ctx->doHitTest()) {
    props.push_back(&id);
    useUniformId = !(id.hasVboPtr() || id.hasSsboPtr());
  }
  for (auto& shaderSrc : shaderSrcs) {
    ShaderUtils::setRenderPropertyTypeInShaderSrc(id, shaderSrc);
    ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(id, shaderSrc, useUniformId);
    boost::replace_first(shaderSrc, "<usePerVertId>", std::to_string(usePerVertId));
  }

  QueryShaderStorageBufferShPtr ssbo;
  if (useSSBO) {
    // double check the uniform buffer's shader block layout
    // matches that in the shader
    CHECK(_dataPtr && _dataPtr->getBaseType() == QueryDataTableBaseType::POLY);
    ssbo = (_perGpuData.size() ? (*_ssboProps.begin())->getSsboPtr(_perGpuData.begin()->first) : nullptr);
    CHECK(ssbo);

    auto glSsbo = ssbo->getGLShaderStorageBufferPtr();
    CHECK(glSsbo->getNumBufferLayouts() == 1);
    auto shaderBlockLayout = glSsbo->getBufferLayoutAtIndex(0);

    std::string shaderBlockCode = shaderBlockLayout->buildShaderBlockCode(
        ssboName, ssboInstanceName, ::Rendering::GL::Resources::StorageQualifier::BUFFER);

    std::string propName;
    std::string colName;
    for (auto& prop : _ssboProps) {
      propName = prop->getName();
      colName = prop->getDataColumnName();
      CHECK(colName.length() > 0) << "prop " << propName << " isn't initialized with buffer data";

      for (auto& shaderSrc : shaderSrcs) {
        boost::replace_first(shaderSrc, "<" + ssboInstanceName + ">", shaderBlockCode);
        boost::replace_all(shaderSrc,
                           ssboInstanceName + "[iSSBOIndex].<" + propName + ">",
                           ssboInstanceName + "[iSSBOIndex]." + colName);
      }
    }
  }

  // now insert any additional functionality
  std::unordered_map<std::string, BaseScale*>::iterator itr;

  std::string funcName, propName, propFuncName;
  ShaderUtils::str_itr_range funcRange;

  for (auto prop : props) {
    propName = prop->getName();
    propFuncName = prop->getGLSLFunc();

    addProjectionFuncToProp(propName, propFuncName);

    std::regex funcRegex(propFuncName + "\\((\\s*[\\w.<>]*\\s*)\\)");
    const ScaleRefShPtr& scalePtr = prop->getScaleReference();
    if (scalePtr != nullptr) {
      // NOTE: Because the domains of scales can be coerced into
      // the render property's type, we need to provide a new
      // set of GLSL code for each scale reference, even tho
      // it is possible to reference the same scale multiple times.

      // TODO(croot): there are ways we can reduce the amount of
      // shader code here. Domains of certain scales can be coerced,
      // but not all scales, so we can find some optimizations there.
      // Also, ranges can not be coerced, so optimizations can be
      // do there as well, but it is likely rare that the same
      // scale be referenced many times at this point (11/9/15), so
      // it's probably not worth the effort to optimize at this point.
      std::string suffix = "_" + prop->getName();
      std::string scaleCode = scalePtr->getGLSLCode(suffix);
      std::string domainType = scalePtr->getDomainGLSLTypeName(suffix);
      funcName = scalePtr->getScaleGLSLFuncName(suffix);

      bool found = false;
      for (auto& shaderSrc : shaderSrcs) {
        if (!shaderSrc.length()) {
          continue;
        }

        funcRange = ShaderUtils::getGLSLFunctionBounds(shaderSrc, propFuncName);
        if (!funcRange.empty()) {
          found = true;

          boost::replace_range(shaderSrc, funcRange, scaleCode);

          if (prop->isDecimal()) {
            if (*prop->getOutTypeGL() == *scalePtr->getDomainTypeGL()) {
              shaderSrc = std::regex_replace(
                  shaderSrc, funcRegex, funcName + "(convertDecimalToDouble($1, " + propName + "_ExpScale))");
            } else {
              shaderSrc = std::regex_replace(
                  shaderSrc,
                  funcRegex,
                  funcName + "(" + domainType + "(convertDecimalToDouble($1, " + propName + "_ExpScale)))");
            }
          } else {
            if (*prop->getInTypeGL() == *scalePtr->getDomainTypeGL()) {
              boost::replace_all(shaderSrc, propFuncName + "(", funcName + "(");
            } else {
              shaderSrc = std::regex_replace(shaderSrc, funcRegex, funcName + "(" + domainType + "($1))");
            }
          }
        }
      }

      RUNTIME_EX_ASSERT(
          found,
          std::string(*this) + ": Cannot find a properly defined \"" + propFuncName + "\" function in the shader.");
    } else if (prop->isDecimal()) {
      for (auto& shaderSrc : shaderSrcs) {
        shaderSrc = std::regex_replace(shaderSrc, funcRegex, "convertDecimalToDouble($1, " + propName + "_ExpScale)");
      }
    }
  }
}

void SymbolMark::_updateShader() {
  if (!_shaderDirty || !_perGpuData.size() || _isEmpty) {
    // early out
    return;
  }

  auto UpdateShaderWithProjection = [&](std::string& vertSrc) {
    if (hasProjection()) {
      const auto projectionPtr = getProjection();
      RUNTIME_EX_ASSERT(projectionPtr, "Symbol mark references projection but no projection object was found.");
      projectionPtr->updateShader(vertSrc, SymbolMarkProjectionPolicy());
    }
  };

  bool doCircleFill = false, doCircleStroke = false, doPolyFill = false, doPolyStroke = false;
  std::vector<std::string> fillShaders, strokeShaders;
  const bool staticShape = isEnumExplicitlyDefined(shape);
  const bool doFill = _doFill();
  if (doFill) {
    std::string fillVertSrc = SymbolTemplate_Vert::source;
    std::string fillFragSrc = SymbolTemplate_Frag::source;

    boost::replace_first(fillVertSrc, "<computeX>", std::to_string(static_cast<int>(_posDimTypes.xType)));
    boost::replace_first(fillVertSrc, "<computeY>", std::to_string(static_cast<int>(_posDimTypes.yType)));
    boost::replace_first(fillVertSrc, "<computeWidth>", std::to_string(static_cast<int>(_posDimTypes.widthType)));
    boost::replace_first(fillVertSrc, "<computeHeight>", std::to_string(static_cast<int>(_posDimTypes.heightType)));
    boost::replace_first(fillVertSrc, "<isFillPass>", "1");
    BaseMark::_setKeyInShaderSrc(fillVertSrc);

    boost::replace_first(fillFragSrc, "<isFillPass>", "1");

    if (!staticShape || shape.getUniformValue() == static_cast<int>(SymbolShapeType::CIRCLE)) {
      doCircleFill = true;
      std::string circleFillVertSrc = fillVertSrc;
      std::string circleFillFragSrc = fillFragSrc;

      boost::replace_first(circleFillVertSrc, "<isCircle>", "1");
      boost::replace_first(circleFillFragSrc, "<isCircle>", "1");

      fillShaders.push_back(circleFillVertSrc);
      fillShaders.push_back(circleFillFragSrc);
    }

    if (!staticShape || shape.getUniformValue() != static_cast<int>(SymbolShapeType::CIRCLE)) {
      doPolyFill = true;
      boost::replace_first(fillVertSrc, "<isCircle>", "0");
      boost::replace_first(fillFragSrc, "<isCircle>", "0");
      fillShaders.push_back(fillVertSrc);
      fillShaders.push_back(fillFragSrc);
    }

    std::vector<BaseRenderProperty*> fillProps = {
        &shape, &x, &x2, &xc, &y, &y2, &yc, &width, &height, &opacity, &fillColor, &fillOpacity};
    _buildShaderSrc(fillShaders, fillProps);

    UpdateShaderWithProjection(fillShaders[0]);
    if (doCircleFill && doPolyFill) {
      UpdateShaderWithProjection(fillShaders[2]);
    }

    BaseMark::_updateShader(fillShaders[0], fillShaders[1]);
    if (doCircleFill && doPolyFill) {
      BaseMark::_updateShader(fillShaders[2], fillShaders[3]);
    }
  }

  const bool doStroke = _doStroke();
  if (doStroke) {
    std::string strokeVertSrc(SymbolTemplate_Vert::source);
    boost::replace_first(strokeVertSrc, "<computeX>", std::to_string(static_cast<int>(_posDimTypes.xType)));
    boost::replace_first(strokeVertSrc, "<computeY>", std::to_string(static_cast<int>(_posDimTypes.yType)));
    boost::replace_first(strokeVertSrc, "<computeWidth>", std::to_string(static_cast<int>(_posDimTypes.widthType)));
    boost::replace_first(strokeVertSrc, "<computeHeight>", std::to_string(static_cast<int>(_posDimTypes.heightType)));
    BaseMark::_setKeyInShaderSrc(strokeVertSrc);

    boost::replace_first(strokeVertSrc, "<isFillPass>", "0");

    if (!staticShape || shape.getUniformValue() == static_cast<int>(SymbolShapeType::CIRCLE)) {
      doCircleStroke = true;

      std::string circleStrokeVertSrc = strokeVertSrc;
      std::string circleStrokeFragSrc = SymbolTemplate_Frag::source;

      boost::replace_first(circleStrokeVertSrc, "<isCircle>", "1");
      boost::replace_first(circleStrokeFragSrc, "<isCircle>", "1");
      boost::replace_first(circleStrokeFragSrc, "<isFillPass>", "0");

      strokeShaders.push_back(circleStrokeVertSrc);
      strokeShaders.push_back(circleStrokeFragSrc);
      strokeShaders.push_back("");
    }

    if (!staticShape || shape.getUniformValue() != static_cast<int>(SymbolShapeType::CIRCLE)) {
      doPolyStroke = true;
      boost::replace_first(strokeVertSrc, "<isCircle>", "0");
      std::string strokeGeomSrc = LineTemplate_Geom::source;
      std::string strokeFragSrc = LineTemplate_Frag::source;
      strokeShaders.push_back(strokeVertSrc);
      strokeShaders.push_back(strokeFragSrc);
      strokeShaders.push_back(strokeGeomSrc);
    }

    std::vector<BaseRenderProperty*> strokeProps = {&shape,
                                                    &x,
                                                    &x2,
                                                    &xc,
                                                    &y,
                                                    &y2,
                                                    &yc,
                                                    &width,
                                                    &height,
                                                    &opacity,
                                                    &strokeColor,
                                                    &strokeWidth,
                                                    &strokeOpacity,
                                                    &lineJoin,
                                                    &miterLimit};  // TODO(croot) : add z
    _buildShaderSrc(strokeShaders, strokeProps);

    UpdateShaderWithProjection(strokeShaders[0]);
    if (doCircleFill && doPolyFill) {
      UpdateShaderWithProjection(strokeShaders[3]);
    }

    BaseMark::_updateShader(strokeShaders[0], strokeShaders[1]);
    if (doCircleStroke && doPolyStroke) {
      BaseMark::_updateShader(strokeShaders[3], strokeShaders[4]);
    }
  }

  GLRenderer* prevRenderer = GLRenderer::getCurrentThreadRenderer();
  GLRenderer* currRenderer = nullptr;
  RootPerGpuDataShPtr qrmGpuData;
  for (auto& itr : _perGpuData) {
    qrmGpuData = itr.second.getRootPerGpuData();
    qrmGpuData->makeActiveOnCurrentThread();
    currRenderer = dynamic_cast<GLRenderer*>(qrmGpuData->rendererPtr.get());

    GLResourceManagerShPtr rsrcMgr = currRenderer->getResourceManager();

    if (doFill) {
      itr.second.extraFillShaders.resize(fillShaders.size() / 2);
      for (size_t i = 0; i < fillShaders.size(); i += 2) {
        itr.second.extraFillShaders[i / 2] =
            rsrcMgr->createShader(ShaderUtils::addShaderExtensionAndPreprocessorInfo(fillShaders[i]),
                                  ShaderUtils::addShaderExtensionAndPreprocessorInfo(fillShaders[i + 1]));
      }
      itr.second.shaderPtr = itr.second.extraFillShaders[0];
    } else {
      itr.second.shaderPtr.reset();
      itr.second.extraFillShaders.clear();
    }

    if (doStroke) {
      itr.second.extraStrokeShaders.resize(strokeShaders.size() / 3);
      for (size_t i = 0; i < strokeShaders.size(); i += 3) {
        itr.second.extraStrokeShaders[i / 3] = rsrcMgr->createShader(
            ShaderUtils::addShaderExtensionAndPreprocessorInfo(strokeShaders[i]),
            ShaderUtils::addShaderExtensionAndPreprocessorInfo(strokeShaders[i + 1]),
            (strokeShaders[i + 2].length() ? ShaderUtils::addShaderExtensionAndPreprocessorInfo(strokeShaders[i + 2])
                                           : ""));
      }
      itr.second.strokeShaderPtr = itr.second.extraStrokeShaders[0];
    } else {
      itr.second.strokeShaderPtr.reset();
      itr.second.extraStrokeShaders.clear();
    }

    // TODO(croot): for marks requiring uniform buffers,
    // should check the shader block layout attached
    // to the uniform buffer with that in the shader when the GLShader
    // is fixed to parse the shader code to add uniform interface block
    // attrs in the order they're defined in the shader because there
    // doesn't seem to be an opengl api to get those in order.
  }

  if (currRenderer && prevRenderer != currRenderer) {
    if (prevRenderer) {
      prevRenderer->makeActiveOnCurrentThread();
    } else {
      currRenderer->makeInactive();
    }
  }

  _shaderDirty = false;

  // set the props dirty to force a rebind with the new shader
  setPropsDirty();
}

void SymbolMark::_buildFillVAO(const GpuId& gpuId,
                               ::Rendering::GL::GLRenderer* renderer,
                               ::Rendering::GL::GLResourceManagerShPtr& rsrcMgr,
                               PerGpuData& gpuData) {
  VboLayoutAttrToShaderAttrMap attrMap, instancedAttrMap;
  buildInstancedGeomData(
      renderer, rsrcMgr, gpuData.instancedGeomVboPtr, gpuData.instancedGeomIboPtr, geomFillData, geomStrokeData);

  CHECK(gpuData.instancedGeomVboPtr->getNumBufferLayouts() == 1);

  int cnt = 0;
  int vboSize = 0;
  int itrSize = 0;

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
                            ": Invalid symbol mark. The sizes of the vertex buffer attributes do not match for gpuId " +
                            std::to_string(gpuId) + ". " + std::to_string(vboSize) + "!=" + std::to_string(itrSize));
    }

    itr->addToVboAttrMap(gpuId, attrMap);
  }

  gpuData.extraFillVaos.clear();
  gpuData.extraFillVaos.resize(gpuData.extraFillShaders.size());

  if (gpuData.extraFillShaders.size() == 1) {
    if (gpuData.extraFillShaders[0]->hasVertexAttribute("shapeu")) {
      instancedAttrMap = {{{gpuData.instancedGeomVboPtr, gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
                           {{"x", "shapeposx"}, {"y", "shapeposy"}, {"u", "shapeu"}, {"v", "shapev"}}}};
    } else {
      instancedAttrMap = {{{gpuData.instancedGeomVboPtr, gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
                           {{"x", "shapeposx"}, {"y", "shapeposy"}}}};
    }

    gpuData.extraFillVaos[0] =
        rsrcMgr->createInstancingVertexArray(instancedAttrMap, attrMap, 1, gpuData.instancedGeomIboPtr);
  } else if (gpuData.extraFillShaders.size() > 1) {
    CHECK(gpuData.extraFillShaders.size() == 2);
    // The circle will be the first shader
    instancedAttrMap = {{{gpuData.instancedGeomVboPtr, gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
                         {{"x", "shapeposx"}, {"y", "shapeposy"}, {"u", "shapeu"}, {"v", "shapev"}}}};
    renderer->bindShader(gpuData.extraFillShaders[0]);
    gpuData.extraFillVaos[0] =
        rsrcMgr->createInstancingVertexArray(instancedAttrMap, attrMap, 1, gpuData.instancedGeomIboPtr);

    instancedAttrMap = {{{gpuData.instancedGeomVboPtr, gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
                         {{"x", "shapeposx"}, {"y", "shapeposy"}}}};
    for (size_t i = 1; i < gpuData.extraFillShaders.size(); ++i) {
      renderer->bindShader(gpuData.extraFillShaders[i]);
      gpuData.extraFillVaos[i] =
          rsrcMgr->createInstancingVertexArray(instancedAttrMap, attrMap, 1, gpuData.instancedGeomIboPtr);
    }
  }

  CHECK(gpuData.extraFillVaos.size());
  gpuData.vaoPtr = gpuData.extraFillVaos[0];
}

void SymbolMark::_buildStrokeVAO(const GpuId& gpuId,
                                 ::Rendering::GL::GLRenderer* renderer,
                                 ::Rendering::GL::GLResourceManagerShPtr& rsrcMgr,
                                 PerGpuData& gpuData) {
  VboLayoutAttrToShaderAttrMap attrMap, instancedAttrMap;
  buildInstancedGeomData(
      renderer, rsrcMgr, gpuData.instancedGeomVboPtr, gpuData.instancedGeomIboPtr, geomFillData, geomStrokeData);

  CHECK(gpuData.instancedGeomVboPtr->getNumBufferLayouts() == 1);
  instancedAttrMap = {{{gpuData.instancedGeomVboPtr, gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
                       {{"x", "shapeposx"}, {"y", "shapeposy"}, {"u", "shapeu"}, {"v", "shapev"}}}};

  int cnt = 0;
  int vboSize = 0;
  int itrSize = 0;

  for (auto& itr : _vboProps) {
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
                            ": Invalid symbol mark. The sizes of the vertex buffer attributes do not match for gpuId " +
                            std::to_string(gpuId) + ". " + std::to_string(vboSize) + "!=" + std::to_string(itrSize));
    }

    itr->addToVboAttrMap(gpuId, attrMap);
  }

  gpuData.extraStrokeVaos.clear();
  gpuData.extraStrokeVaos.resize(gpuData.extraStrokeShaders.size());

  if (gpuData.extraStrokeShaders.size() == 1) {
    if (gpuData.extraStrokeShaders[0]->hasVertexAttribute("shapeu")) {
      instancedAttrMap = {{{gpuData.instancedGeomVboPtr, gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
                           {{"x", "shapeposx"}, {"y", "shapeposy"}, {"u", "shapeu"}, {"v", "shapev"}}}};
      gpuData.extraStrokeVaos[0] =
          rsrcMgr->createInstancingVertexArray(instancedAttrMap, attrMap, 1, gpuData.instancedGeomIboPtr);
    } else {
      instancedAttrMap = {{{gpuData.instancedGeomVboPtr, gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
                           {{"x", "shapeposx"}, {"y", "shapeposy"}}}};
      gpuData.extraStrokeVaos[0] = rsrcMgr->createInstancingVertexArray(instancedAttrMap, attrMap, 1);
    }
  } else if (gpuData.extraStrokeShaders.size() > 1) {
    CHECK(gpuData.extraStrokeShaders.size() == 2);
    // The circle will be the first shader
    instancedAttrMap = {{{gpuData.instancedGeomVboPtr, gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
                         {{"x", "shapeposx"}, {"y", "shapeposy"}, {"u", "shapeu"}, {"v", "shapev"}}}};
    renderer->bindShader(gpuData.extraStrokeShaders[0]);
    gpuData.extraStrokeVaos[0] =
        rsrcMgr->createInstancingVertexArray(instancedAttrMap, attrMap, 1, gpuData.instancedGeomIboPtr);

    instancedAttrMap = {{{gpuData.instancedGeomVboPtr, gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
                         {{"x", "shapeposx"}, {"y", "shapeposy"}}}};
    for (size_t i = 1; i < gpuData.extraStrokeShaders.size(); ++i) {
      renderer->bindShader(gpuData.extraStrokeShaders[i]);
      gpuData.extraStrokeVaos[i] = rsrcMgr->createInstancingVertexArray(instancedAttrMap, attrMap, 1);
    }
  }

  CHECK(gpuData.extraStrokeVaos.size());
  gpuData.strokeVaoPtr = gpuData.extraStrokeVaos[0];
}

void SymbolMark::_bindUniformProperties(::Rendering::GL::Resources::GLShader* activeShader,
                                        const std::set<const BaseRenderProperty*>& props,
                                        const bool isFillPass) {
  std::unordered_map<std::string, std::string> subroutines;

  // TODO(croot): create a static invalidKeyAttrName string on the class
  static const std::string invalidKeyAttrName = "invalidKey";
  if (key.hasVboPtr()) {
    if (activeShader->hasUniformAttribute(invalidKeyAttrName)) {
      auto type = activeShader->getUniformAttributeGLType(invalidKeyAttrName);
      auto vboPtr = key.getVboPtr();
      CHECK(vboPtr);
      auto queryResultBuffer = dynamic_cast<QueryResultVertexBuffer*>(vboPtr.get());
      if (queryResultBuffer) {
        auto queryDataLayoutPtr = queryResultBuffer->getQueryDataLayout();
        CHECK(queryDataLayoutPtr);
        if (type == GL_INT) {
          activeShader->setUniformAttribute<int>(invalidKeyAttrName, static_cast<int>(queryDataLayoutPtr->invalidKey));
        } else if (type == GL_INT64_NV) {
          activeShader->setUniformAttribute<int64_t>(invalidKeyAttrName, queryDataLayoutPtr->invalidKey);
        } else {
          THROW_RUNTIME_EX("Unsupported invalid key gl type " + ::Rendering::GL::gl_type_to_string(type));
        }
      }
    }
  }

  for (auto prop : _vboProps) {
    if ((props.find(prop) != props.end() && activeShader->hasVertexAttribute(prop->getName())) ||
        prop->hasAccumulatorScale()) {
      const ScaleRefShPtr& scalePtr = prop->getScaleReference();
      if (scalePtr != nullptr) {
        scalePtr->bindUniformsToRenderer(activeShader, subroutines, "_" + prop->getName());
      }
    }
  }

  for (auto prop : _uniformProps) {
    if ((props.find(prop) != props.end() && activeShader->hasUniformAttribute(prop->getName())) ||
        prop->hasAccumulatorScale()) {
      const ScaleRefShPtr& scalePtr = prop->getScaleReference();

      if (scalePtr != nullptr) {
        scalePtr->bindUniformsToRenderer(activeShader, subroutines, "_" + prop->getName());
      }

      if (activeShader->hasUniformAttribute(prop->getName())) {
        prop->bindUniformToRenderer(activeShader, prop->getName());
      }
    }
  }

  for (auto prop : _decimalProps) {
    if (props.find(prop) != props.end()) {
      prop->bindUniformScaleToRenderer(activeShader);
    }
  }

  // TODO(croot): fold this into the base class
  if (_ctx->doHitTest() && _dataPtr) {
    auto sqlDataPtr = std::dynamic_pointer_cast<BaseQueryDataTableSQL>(_dataPtr);
    auto jsonDataPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(_dataPtr);
    if (sqlDataPtr && jsonDataPtr) {
      auto tableId = sqlDataPtr->getPrimaryTableId();
      auto idx = _ctx->getDataIndex(jsonDataPtr->getNameRef());
      CHECK(idx >= 0 && idx < 31);
      activeShader->setUniformAttribute("uTableId", tableId);
      activeShader->setUniformAttribute("uDataId", idx);
      activeShader->setUniformAttribute("uNodeIdx", static_cast<int>(_ctx->getNodeIdx()));
    }
  }

  BaseMark::_bindUniformProperties(activeShader);

  float pivotx = (_posDimTypes.xType == CoordinateType::CENTER ? 0.0f : 0.5f);
  float pivoty = (_posDimTypes.yType == CoordinateType::CENTER ? 0.0f : 0.5f);

  ::Rendering::Colors::ColorType colorType;
  // Note that some GLSL compilers do not optimize out all subroutines. Here we check to see if the unpackColor
  // subroutine still exists in the shader.
  bool unpackColor;
  if (isFillPass) {
    colorType = fillColor.getColorType();
    unpackColor = fillColor.isColorPacked() || activeShader->hasSubroutine("unpackColor");
  } else {
    colorType = strokeColor.getColorType();
    unpackColor = strokeColor.isColorPacked() || activeShader->hasSubroutine("unpackColor");
  }

  switch (colorType) {
    case ::Rendering::Colors::ColorType::RGBA:
      subroutines["transformColorToRGB"] = "transformRGBtoRGB";
      if (unpackColor) {
        subroutines["unpackColor"] = "unpackRGBAColor";
      }
      break;
    case ::Rendering::Colors::ColorType::HSL:
      subroutines["transformColorToRGB"] = "transformHSLtoRGB";
      break;
    case ::Rendering::Colors::ColorType::LAB:
      subroutines["transformColorToRGB"] = "transformLABtoRGB";
      if (unpackColor) {
        subroutines["unpackColor"] = "unpackLABColor";
      }
      break;
    case ::Rendering::Colors::ColorType::HCL:
      subroutines["transformColorToRGB"] = "transformHCLtoRGB";
      break;
  }

  if (subroutines.size()) {
    activeShader->setSubroutines(subroutines);
  }

  activeShader->setUniformAttribute("uViewProjMatrix", _ctx->getViewProjMatrix().getDataArrayRef());
  activeShader->setUniformAttribute("uPivotx", pivotx);
  activeShader->setUniformAttribute("uPivoty", pivoty);
}

void SymbolMark::_updateRenderPropertyGpuResources(const QueryRendererContext* ctx,
                                                   const std::set<GpuId>& usedGpus,
                                                   const std::set<GpuId>& unusedGpus) {
  shape.initGpuResources(ctx, usedGpus, unusedGpus);
  x.initGpuResources(ctx, usedGpus, unusedGpus);
  x2.initGpuResources(ctx, usedGpus, unusedGpus);
  xc.initGpuResources(ctx, usedGpus, unusedGpus);
  y.initGpuResources(ctx, usedGpus, unusedGpus);
  y2.initGpuResources(ctx, usedGpus, unusedGpus);
  yc.initGpuResources(ctx, usedGpus, unusedGpus);
  width.initGpuResources(ctx, usedGpus, unusedGpus);
  height.initGpuResources(ctx, usedGpus, unusedGpus);
  id.initGpuResources(ctx, usedGpus, unusedGpus);
  opacity.initGpuResources(ctx, usedGpus, unusedGpus);
  fillColor.initGpuResources(ctx, usedGpus, unusedGpus);
  strokeColor.initGpuResources(ctx, usedGpus, unusedGpus);
  strokeWidth.initGpuResources(ctx, usedGpus, unusedGpus);
  lineJoin.initGpuResources(ctx, usedGpus, unusedGpus);
  miterLimit.initGpuResources(ctx, usedGpus, unusedGpus);
  fillOpacity.initGpuResources(ctx, usedGpus, unusedGpus);
  strokeOpacity.initGpuResources(ctx, usedGpus, unusedGpus);
}

bool SymbolMark::draw(GLRenderer* renderer, const GpuId& gpuId) {
  // NOTE: shader should have been updated before calling this
  auto itr = _perGpuData.find(gpuId);
  if (itr == _perGpuData.end() || _isEmpty) {
    return false;
  }

  RootPerGpuDataShPtr qrmGpuData = itr->second.getRootPerGpuData();
  CHECK(qrmGpuData);

  ::Rendering::Renderer* rndr = qrmGpuData->rendererPtr.get();
  CHECK(rndr == renderer);

  // TODO(scb): when rendering with transparency combining strokes
  // and fill, we need to properly depth sort in order to correctly composite
  // the strokes with the fill

  const auto currEnableDepth = renderer->getAttr<bool>(GL_DEPTH_TEST);
  const auto currClearDepth = renderer->getAttr<float>(GL_DEPTH_CLEAR_VALUE);
  const auto currDepthFunc = renderer->getAttr<GLenum>(GL_DEPTH_FUNC);

  ScopeGuard const depthtestScopeGuard = [renderer, currEnableDepth, currDepthFunc, currClearDepth] {
    renderer->setEnabled(GL_DEPTH_TEST, currEnableDepth);
    renderer->setDepthFunc(currDepthFunc);
    renderer->setClearDepth(currClearDepth);
  };

  renderer->enable(GL_DEPTH_TEST);
  renderer->setClearDepth(0.0f);
  renderer->setDepthFunc(GL_GEQUAL);
  renderer->clearDepth();

  // now draw symbols, starting with fill
  if (itr->second.shaderPtr) {
    CHECK(itr->second.vaoPtr);

    if (isEnumExplicitlyDefined(shape, gpuId)) {
      renderer->bindShader(itr->second.shaderPtr);
      renderer->bindVertexArray(itr->second.vaoPtr);
      _bindUniformProperties(itr->second.shaderPtr.get(), _fillProps, true);

      const auto numInstances = itr->second.vaoPtr->numInstances();
      itr->second.shaderPtr->setUniformAttribute("totalNumInstances", std::max(static_cast<int>(numInstances) - 1, 1));

      auto idx = shape.getUniformValue();
      itr->second.shaderPtr->setUniformAttribute("currShapeType", idx);

      if (hasProjection()) {
        ShaderUtils::bindViewportToShader(renderer, itr->second.shaderPtr, ShaderUtils::ViewportBindMode::HeightWidth);
      }

      renderer->drawInstancedIndexBuffers(
          GL_TRIANGLES, geomFillData[idx].firstIndex, geomFillData[idx].count, 0, numInstances);
    } else {
      // TODO(croot): if a scale is being used, just traverse the shapes that are
      // actually used in the scale.
      // TODO(croot): do a pre-compute pass that will A) compute all the scales first
      // to avoid duplicating efforts in multiple passes and B) possibly sort by
      // shape type and draw instanced vertex buffers for each sorted shape (with associated
      // instance count). The latter sort and possibly shape counts could be done in
      // sql if we had a structured API

      CHECK(itr->second.extraFillShaders.size() == 2 && itr->second.extraFillVaos.size() == 2);

      // do circle first, it's rendered differently than the rest, so it
      // uses a different shader. Circle shader will be the first one in
      // the extra list
      auto shaderPtr = itr->second.extraFillShaders[0];
      auto vaoPtr = itr->second.extraFillVaos[0];
      renderer->bindShader(shaderPtr);
      renderer->bindVertexArray(vaoPtr);

      if (hasProjection()) {
        ShaderUtils::bindViewportToShader(renderer, shaderPtr, ShaderUtils::ViewportBindMode::HeightWidth);
      }

      _bindUniformProperties(shaderPtr.get(), _fillProps, true);
      auto numInstances = vaoPtr->numInstances();
      shaderPtr->setUniformAttribute("totalNumInstances", std::max(static_cast<int>(numInstances) - 1, 1));

      const auto circleIdx = static_cast<int>(SymbolShapeType::CIRCLE);
      shaderPtr->setUniformAttribute("currShapeType", circleIdx);
      renderer->drawInstancedIndexBuffers(
          GL_TRIANGLES, geomFillData[circleIdx].firstIndex, geomFillData[circleIdx].count, 0, numInstances);

      shaderPtr = itr->second.extraFillShaders[1];
      vaoPtr = itr->second.extraFillVaos[1];
      renderer->bindShader(shaderPtr);
      renderer->bindVertexArray(vaoPtr);

      if (hasProjection()) {
        ShaderUtils::bindViewportToShader(renderer, shaderPtr, ShaderUtils::ViewportBindMode::HeightWidth);
      }

      _bindUniformProperties(shaderPtr.get(), _fillProps, true);
      numInstances = vaoPtr->numInstances();
      shaderPtr->setUniformAttribute("totalNumInstances", std::max(static_cast<int>(numInstances) - 1, 1));
      for (int i = 0; i < static_cast<int>(SymbolShapeType::MAX_SHAPE_TYPE); ++i) {
        if (i == circleIdx) {
          continue;
        }
        shaderPtr->setUniformAttribute("currShapeType", i);
        renderer->drawInstancedIndexBuffers(
            GL_TRIANGLES, geomFillData[i].firstIndex, geomFillData[i].count, 0, numInstances);
      }
    }
  }

  // now draw outlines
  if (itr->second.strokeShaderPtr) {
    CHECK(itr->second.strokeVaoPtr);

    if (isEnumExplicitlyDefined(shape, gpuId)) {
      renderer->bindShader(itr->second.strokeShaderPtr);
      renderer->bindVertexArray(itr->second.strokeVaoPtr);
      _bindUniformProperties(itr->second.strokeShaderPtr.get(), _strokeProps, false);
      const auto numInstances = itr->second.strokeVaoPtr->numInstances();
      itr->second.strokeShaderPtr->setUniformAttribute("totalNumInstances",
                                                       std::max(static_cast<int>(numInstances) - 1, 1));
      auto idx = shape.getUniformValue();
      itr->second.strokeShaderPtr->setUniformAttribute("currShapeType", idx);
      if (idx == static_cast<int>(SymbolShapeType::CIRCLE)) {
        if (hasProjection()) {
          ShaderUtils::bindViewportToShader(
              renderer, itr->second.strokeShaderPtr, ShaderUtils::ViewportBindMode::HeightWidth);
        }
        renderer->drawInstancedIndexBuffers(
            GL_TRIANGLES, geomFillData[idx].firstIndex, geomFillData[idx].count, 0, numInstances);
      } else {
        ShaderUtils::bindViewportToShader(renderer, itr->second.strokeShaderPtr, ShaderUtils::ViewportBindMode::All);
        renderer->drawInstancedVertexBuffers(
            GL_LINE_STRIP_ADJACENCY, geomStrokeData[idx].firstIndex, geomStrokeData[idx].count, 0, numInstances);
      }
    } else {
      // TODO(croot): if a scale is being used, just traverse the shapes that are
      // actually used in the scale.
      // TODO(croot): do a pre-compute pass that will A) compute all the scales first
      // to avoid duplicating efforts in multiple passes and B) possibly sort by
      // shape type and draw instanced vertex buffers for each sorted shape (with associated
      // instance count). The latter sort and possibly shape counts could be done in
      // sql if we had a structured API

      // do circle first, it's rendered differently than the rest, so it
      // uses a different shader. Circle shader will be the first one in
      // the extra list
      auto shaderPtr = itr->second.extraStrokeShaders[0];
      auto vaoPtr = itr->second.extraStrokeVaos[0];
      renderer->bindShader(shaderPtr);
      renderer->bindVertexArray(vaoPtr);

      if (hasProjection()) {
        ShaderUtils::bindViewportToShader(renderer, shaderPtr, ShaderUtils::ViewportBindMode::HeightWidth);
      }

      _bindUniformProperties(shaderPtr.get(), _strokeProps, false);
      auto numInstances = vaoPtr->numInstances();
      shaderPtr->setUniformAttribute("totalNumInstances", std::max(static_cast<int>(numInstances) - 1, 1));

      const auto circleIdx = static_cast<int>(SymbolShapeType::CIRCLE);
      shaderPtr->setUniformAttribute("currShapeType", circleIdx);
      renderer->drawInstancedIndexBuffers(
          GL_TRIANGLES, geomFillData[circleIdx].firstIndex, geomFillData[circleIdx].count, 0, numInstances);

      shaderPtr = itr->second.extraStrokeShaders[1];
      vaoPtr = itr->second.extraStrokeVaos[1];
      renderer->bindShader(shaderPtr);
      renderer->bindVertexArray(vaoPtr);
      _bindUniformProperties(shaderPtr.get(), _strokeProps, false);
      numInstances = vaoPtr->numInstances();
      shaderPtr->setUniformAttribute("totalNumInstances", std::max(static_cast<int>(numInstances) - 1, 1));

      ShaderUtils::bindViewportToShader(renderer, shaderPtr, ShaderUtils::ViewportBindMode::All);

      for (int i = 0; i < static_cast<int>(SymbolShapeType::MAX_SHAPE_TYPE); ++i) {
        if (i == circleIdx) {
          continue;
        }
        itr->second.strokeShaderPtr->setUniformAttribute("currShapeType", i);
        renderer->drawInstancedVertexBuffers(
            GL_LINE_STRIP_ADJACENCY, geomStrokeData[i].firstIndex, geomStrokeData[i].count, 0, numInstances);
      }
    }
  }

  return true;
}

SymbolMark::operator std::string() const {
  return "SymbolMark " + to_string(_ctx->getUserWidgetIds());
}

}  // namespace QueryRenderer
