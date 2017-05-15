#include "SymbolMark.h"
#include "shaders/symbolTemplate_vert.h"
#include "shaders/symbolTemplate_frag.h"
#include "shaders/symbolDynamicTemplate_vert.h"
#include "shaders/symbolDynamicTemplate_geom.h"
#include "shaders/lineTemplate_geom.h"
#include "shaders/lineTemplate_frag.h"
#include "../Utils/ShaderUtils.h"

#include <Rendering/Renderer/GL/GLResourceManager.h>
#include <boost/algorithm/string/find.hpp>

namespace QueryRenderer {

using ::Rendering::GL::GLRenderer;
using ::Rendering::GL::GLResourceManagerShPtr;
using ::Rendering::GL::Resources::GLShader;
using ::Rendering::GL::Resources::GLInterleavedBufferLayout;
using ::Rendering::GL::Resources::GLInterleavedBufferLayoutShPtr;
using ::Rendering::GL::Resources::GLVertexBuffer;
using ::Rendering::GL::Resources::VboLayoutAttrToShaderAttrMap;
using rapidjson::Value;

static rapidjson::Value::ConstMemberIterator initPropFromJSONObj(
    const QueryRendererContextShPtr& ctx,
    const QueryDataTableShPtr& dataPtr,
    const rapidjson::Value& propObj,
    BaseRenderProperty* prop,
    rapidjson::Pointer& propJsonPath,
    const rapidjson::Pointer& propertiesJsonPath,
    std::function<void(const std::string& propName, const rapidjson::Value&)> validateTypeFunc = nullptr,
    std::function<void(const rapidjson::Value&)> postUpdateFunc = nullptr,
    std::function<void(const rapidjson::Value&)> postUpToDateFunc = nullptr,
    std::function<void(const rapidjson::Value&)> postEmptyFunc = nullptr) {
  auto propName = prop->getName();
  auto mitr = propObj.FindMember(propName.c_str());

  if (mitr != propObj.MemberEnd()) {
    if (!ctx->isJSONCacheUpToDate(propJsonPath, mitr->value)) {
      propJsonPath = propertiesJsonPath.Append(propName.c_str(), propName.length());
      if (validateTypeFunc) {
        validateTypeFunc(propName, mitr->value);
      }
      prop->initializeFromJSONObj(mitr->value, propJsonPath, dataPtr);
      if (postUpdateFunc) {
        postUpdateFunc(mitr->value);
      }
    } else {
      propJsonPath = propertiesJsonPath.Append(propName.c_str(), propName.length());
      if (postUpToDateFunc) {
        postUpToDateFunc(mitr->value);
      }
    }
  } else {
    // empty the json path
    propJsonPath = rapidjson::Pointer();

    if (postEmptyFunc) {
      postEmptyFunc(mitr->value);
    }
  }

  return mitr;
}

static bool isEnumExplicitlyDefined(const EnumRenderProperty& enumProp, int gpuId = -1) {
  if (gpuId >= 0) {
    return !enumProp.usesScaleConfig() && !enumProp.hasVboPtr(gpuId) && !enumProp.hasUboPtr(gpuId);
  } else {
    return !enumProp.usesScaleConfig() && !enumProp.hasVboPtr() && !enumProp.hasUboPtr();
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

std::vector<::Rendering::GL::Resources::IndirectDrawIndexData> SymbolMark::geomFillData = {};
std::vector<::Rendering::GL::Resources::IndirectDrawVertexData> SymbolMark::geomStrokeData = {};

SymbolMark::SymbolMark(const rapidjson::Value& obj,
                       const rapidjson::Pointer& objPath,
                       const QueryRendererContextShPtr& ctx)
    : BaseMark(GeomType::SYMBOLS, ctx, obj, objPath, QueryDataTableBaseType::BASIC_VBO, false),
      shape(this,
            "shape",
            QueryDataType::SYMBOL_SHAPE_ENUM,
            ctx,
            true,
            true,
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
      fillColor(this, "fillColor", ctx),
      strokeColor(this, "strokeColor", ctx, true, false),
      strokeWidth(this, "strokeWidth", ctx),
      lineJoin(this,
               "lineJoin",
               QueryDataType::LINE_JOIN_ENUM,
               ctx,
               false,
               true,
               convertStringToLineJoinEnum),  // lineJoin, do not support scales at first
      miterLimit(this, "miterLimit", ctx, false),
      _fillProps({&shape, &x, &x2, &xc, &y, &y2, &yc, &width, &height, &fillColor}),
      _strokeProps(
          {&shape, &x, &x2, &xc, &y, &y2, &yc, &width, &height, &strokeColor, &strokeWidth, &lineJoin, &miterLimit}) {
  if (_ctx->doHitTest()) {
    _fillProps.insert(&id);
    _strokeProps.insert(&id);
  }

  _initPropertiesFromJSONObj(obj, objPath);
  _initGpuResources(_ctx.get(), true);
  _jsonPath = objPath;
  _updateShader();
}

SymbolMark::~SymbolMark() {}

std::set<BaseRenderProperty*> SymbolMark::_getUsedProps() {
  std::set<BaseRenderProperty*> rtn = {&shape,
                                       &x,
                                       &x2,
                                       &xc,
                                       &y,
                                       &y2,
                                       &yc,
                                       &width,
                                       &height,
                                       &fillColor,
                                       &strokeColor,
                                       &strokeWidth,
                                       &lineJoin,
                                       &miterLimit};  // TODO(croot) add z
  if (_ctx->doHitTest()) {
    rtn.insert(&id);
  }
  return rtn;
}

void SymbolMark::_initPropertiesFromJSONObj(const rapidjson::Value& obj, const rapidjson::Pointer& objPath) {
  // TODO(croot): move "properties" to a static const somewhere
  std::string propertiesProp = "properties";

  rapidjson::Value::ConstMemberIterator mitr;

  RUNTIME_EX_ASSERT((mitr = obj.FindMember(propertiesProp.c_str())) != obj.MemberEnd(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        _ctx->getUserWidgetIds(), obj, "mark objects must have a \"properties\" property."));

  const rapidjson::Value& propObj = mitr->value;

  if (!_ctx->isJSONCacheUpToDate(_propertiesJsonPath, propObj)) {
    _propertiesJsonPath = objPath.Append(propertiesProp.c_str(), propertiesProp.length());

    RUNTIME_EX_ASSERT(
        propObj.IsObject(),
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(), propObj, "The \"properties\" property of marks must be a json object."));

    const auto objNumCheck = [this](const std::string& propName, const rapidjson::Value& jsonval) {
      RUNTIME_EX_ASSERT((jsonval.IsObject() || jsonval.IsNumber()),
                        RapidJSONUtils::getJsonParseErrorStr(
                            _ctx->getUserWidgetIds(),
                            jsonval,
                            "\"" + propName + "\" mark property must be a scale/data reference or a number."));
    };

    const auto objColorCheck = [this](const std::string& propName, const rapidjson::Value& jsonval) {
      RUNTIME_EX_ASSERT(
          (jsonval.IsObject() || jsonval.IsString()) || jsonval.IsInt() || jsonval.IsUint(),
          RapidJSONUtils::getJsonParseErrorStr(_ctx->getUserWidgetIds(),
                                               jsonval,
                                               "\"" + propName + "\" mark color property must be a scale/data "
                                                                 "reference, a string, or a color packed "
                                                                 "into a 32-bit int/uint."));
    };

    const auto objEnumCheck = [this](const std::string& propName, const rapidjson::Value& jsonval) {
      RUNTIME_EX_ASSERT(
          jsonval.IsInt() || jsonval.IsUint64() || jsonval.IsString(),
          RapidJSONUtils::getJsonParseErrorStr(
              _ctx->getUserWidgetIds(),
              jsonval,
              "\"" + propName + "\" mark enum property must be an enum value (i.e. an int or a string)."));
    };

    const auto initPropFunc = std::bind(initPropFromJSONObj,
                                        _ctx,
                                        _dataPtr,
                                        std::placeholders::_1,
                                        std::placeholders::_2,
                                        std::placeholders::_3,
                                        _propertiesJsonPath,
                                        std::placeholders::_4,
                                        std::placeholders::_5,
                                        std::placeholders::_6,
                                        std::placeholders::_7);

    auto preIsStaticShape = isEnumExplicitlyDefined(shape);
    initPropFunc(propObj,
                 &shape,
                 _shapeJsonPath,
                 [this](const std::string& propName, const rapidjson::Value& jsonval) {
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
                 [this](const Value&) {
                   // set default shape to "square"
                   shape.initializeValue(static_cast<int>(SymbolShapeType::SQUARE));
                 });
    if (preIsStaticShape != isEnumExplicitlyDefined(shape)) {
      setShaderDirty();
    }

    initPropFunc(
        propObj,
        &x,
        _xJsonPath,
        objNumCheck,
        [&](const Value& jsonval) { initPropFunc(propObj, &x2, _x2JsonPath, objNumCheck, nullptr, nullptr, nullptr); },
        nullptr,
        [&](const Value& jsonval) {
          initPropFunc(propObj, &x2, _x2JsonPath, objNumCheck, nullptr, nullptr, [&](const Value& jsonval) {
            initPropFunc(
                propObj, &xc, _xcJsonPath, objNumCheck, nullptr, nullptr, [this, &propObj](const Value& jsonval) {
                  THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
                      _ctx->getUserWidgetIds(),
                      propObj,
                      "An \"" + x.getName() + "\", \"" + x2.getName() + "\", or \"" + xc.getName() +
                          "\" mark property must exist for symbol marks."));
                });
          });
        });

    initPropFunc(propObj,
                 &y,
                 _yJsonPath,
                 objNumCheck,
                 [&](const Value&) { initPropFunc(propObj, &y2, _y2JsonPath, objNumCheck, nullptr, nullptr, nullptr); },
                 nullptr,
                 [&](const Value&) {
                   initPropFunc(propObj, &y2, _y2JsonPath, objNumCheck, nullptr, nullptr, [&](const Value&) {
                     initPropFunc(
                         propObj, &yc, _ycJsonPath, objNumCheck, nullptr, nullptr, [this, &propObj](const Value&) {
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
      initPropFunc(propObj, &width, _widthJsonPath, objNumCheck, nullptr, nullptr, [this, &propObj](const Value&) {
        THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(),
            propObj,
            "A \"" + width.getName() + "\" mark property must exist for symbol marks if either the \"" + x.getName() +
                "\" or \"" + x2.getName() + "\" aren't defined."));
      });
    } else {
      _widthJsonPath = rapidjson::Pointer();
    }

    if (!_yJsonPath.GetTokenCount() || !_y2JsonPath.GetTokenCount()) {
      initPropFunc(propObj, &height, _heightJsonPath, objNumCheck, nullptr, nullptr, [this, &propObj](const Value&) {
        THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getUserWidgetIds(),
            propObj,
            "A \"" + height.getName() + "\" mark property must exist for symbol marks if either the \"" + y.getName() +
                "\" or \"" + y2.getName() + "\" aren't defined."));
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

    initPropFunc(propObj, &fillColor, _fillColorJsonPath, objColorCheck, nullptr, nullptr, [this](const Value&) {
      fillColor.initializeValue(::Rendering::Colors::ColorUnion(0.0f, 0.0f, 0.0f, 1.0f));
    });

    initPropFunc(propObj, &strokeColor, _strokeColorJsonPath, objColorCheck, nullptr, nullptr, [this](const Value&) {
      strokeColor.initializeValue(::Rendering::Colors::ColorUnion(1.0f, 1.0f, 1.0f, 1.0f));
    });

    initPropFunc(propObj, &strokeWidth, _strokeWidthJsonPath, objNumCheck, nullptr, nullptr, [this](const Value&) {
      strokeWidth.initializeValue(0);
    });

    initPropFunc(propObj, &lineJoin, _lineJoinJsonPath, objEnumCheck, nullptr, nullptr, [this](const Value&) {
      lineJoin.initializeValue(static_cast<int>(LineJoinType::MITER));
    });

    initPropFunc(propObj, &miterLimit, _miterLimitJsonPath, objNumCheck, nullptr, nullptr, [this](const Value&) {
      // set default miterLimit to 10.0
      miterLimit.initializeValue(10.0);
    });

    if (_ctx->doHitTest()) {
      initPropFunc(
          propObj,
          &id,
          _idJsonPath,
          [this](const std::string&, const Value& jsonval) {
            RUNTIME_EX_ASSERT(
                jsonval.IsObject(),
                RapidJSONUtils::getJsonParseErrorStr(
                    _ctx->getUserWidgetIds(),
                    jsonval,
                    "\"" + id.getName() + "\" is a special mark property that must be defined by a data reference."));
          },
          nullptr,
          nullptr,
          [this](const Value&) {
            if (_dataPtr != nullptr) {
              id.initializeFromData(DataTable::defaultIdColumnName, _dataPtr);
            } else {
              id.initializeValue(0);  // reaching here "should" guarantee that there's only
                                      // 1 row of data
            }
          });
    } else {
      // clear out id path
      _idJsonPath = rapidjson::Pointer();
    }

    _updateProps(_getUsedProps());
  } else {
    _propertiesJsonPath = objPath.Append(propertiesProp.c_str(), propertiesProp.length());
  }
}

bool SymbolMark::_doFill() {
  return (fillColor.hasVboPtr() || fillColor.hasUboPtr() || fillColor.getUniformValue().opacity() > 0);
}

bool SymbolMark::_doStroke() {
  return ((strokeWidth.hasVboPtr() || strokeWidth.hasUboPtr() || strokeWidth.getUniformValue() > 0) &&
          (strokeColor.hasVboPtr() || strokeColor.hasUboPtr() || strokeColor.getUniformValue().opacity() > 0));
}

void SymbolMark::_buildShaderSrc(std::vector<std::string>& shaderSrcs,
                                 std::vector<BaseRenderProperty*>& props,
                                 const std::string& uniformBlockName,
                                 const std::string& uniformBlockInstanceName) {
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

  // TODO(croot): support per vertex widths?
  bool usePerVertWidth = false;
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(shaderSrc, "<usePerVertWidth>", std::to_string(usePerVertWidth));
  }

  bool useUniformBuffer = (_uboProps.size() > 0);
  for (auto& shaderSrc : shaderSrcs) {
    boost::replace_first(shaderSrc, "<useUniformBuffer>", std::to_string(useUniformBuffer));
  }

  for (auto& prop : _vboProps) {
    for (auto& shaderSrc : shaderSrcs) {
      ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(*prop, shaderSrc, false);
    }
  }

  for (auto& prop : _uboProps) {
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
    useUniformId = !(id.hasVboPtr() || id.hasUboPtr());
  }
  for (auto& shaderSrc : shaderSrcs) {
    ShaderUtils::setRenderPropertyTypeInShaderSrc(id, shaderSrc);
    ShaderUtils::setRenderPropertyAttrTypeInShaderSrc(id, shaderSrc, useUniformId);
    boost::replace_first(shaderSrc, "<usePerVertId>", std::to_string(usePerVertId));
  }

  QueryUniformBufferShPtr ubo;
  if (useUniformBuffer) {
    // double check the uniform buffer's shader block layout
    // matches that in the shader
    CHECK(_dataPtr && _dataPtr->getBaseType() == QueryDataTableBaseType::POLY);
    ubo = (_perGpuData.size() ? (*_uboProps.begin())->getUboPtr(_perGpuData.begin()->first) : nullptr);
    CHECK(ubo);

    auto glUbo = ubo->getGLUniformBufferPtr();
    CHECK(glUbo->getNumBufferLayouts() == 1);
    auto shaderBlockLayout = glUbo->getBufferLayoutAtIndex(0);

    std::string shaderBlockCode = shaderBlockLayout->buildShaderBlockCode(
        uniformBlockName, uniformBlockInstanceName, ::Rendering::GL::Resources::StorageQualifier::UNIFORM);

    std::string propName;
    std::string colName;
    for (auto& prop : _uboProps) {
      propName = prop->getName();
      colName = prop->getDataColumnName();
      CHECK(colName.length() > 0) << "prop " << propName << " isn't initialized with buffer data";

      for (auto& shaderSrc : shaderSrcs) {
        boost::replace_first(shaderSrc, "<" + uniformBlockInstanceName + ">", shaderBlockCode);
        boost::replace_all(
            shaderSrc, uniformBlockInstanceName + ".<" + propName + ">", uniformBlockInstanceName + "." + colName);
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
      std::string suffix = "_" + propName;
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

  std::string fragSrc(SymbolTemplate_Frag::source);

  std::vector<std::string> fillShaders, lineShaders;
  const bool doFill = _doFill();
  if (doFill) {
    const bool staticShape = isEnumExplicitlyDefined(shape);
    std::string fillVertSrc = staticShape ? SymbolTemplate_Vert::source : SymbolDynamicTemplate_Vert::source;
    boost::replace_first(fillVertSrc, "<computeX>", std::to_string(static_cast<int>(_posDimTypes.xType)));
    boost::replace_first(fillVertSrc, "<computeY>", std::to_string(static_cast<int>(_posDimTypes.yType)));
    boost::replace_first(fillVertSrc, "<computeWidth>", std::to_string(static_cast<int>(_posDimTypes.widthType)));
    boost::replace_first(fillVertSrc, "<computeHeight>", std::to_string(static_cast<int>(_posDimTypes.heightType)));
    boost::replace_first(fillVertSrc, "<isFillPass>", "1");
    BaseMark::_setKeyInShaderSrc(fillVertSrc);

    std::string geomSrc = staticShape ? "" : SymbolDynamicTemplate_Geom::source;
    boost::replace_first(geomSrc, "<isFillPass>", "1");

    fillShaders = {fillVertSrc, fragSrc, geomSrc};

    std::vector<BaseRenderProperty*> fillProps = {
        &shape, &x, &x2, &xc, &y, &y2, &yc, &width, &height, &fillColor};  // TODO(croot): add z
    _buildShaderSrc(fillShaders, fillProps);

    BaseMark::_updateShader(fillShaders[0], fillShaders[1]);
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
    std::string strokeGeomSrc = LineTemplate_Geom::source;
    auto range = boost::find_first(strokeGeomSrc, "// end input data");
    CHECK(!range.empty());
    strokeGeomSrc.insert(range.begin() - strokeGeomSrc.cbegin(),
                         "in uint gShapeType[];\n"
                         "in vec2 gouterUVCoord[];\n"
                         "in vec2 ginnerUVCoord[];\n");

    range = boost::find_first(strokeGeomSrc, "// end output data");
    CHECK(!range.empty());
    strokeGeomSrc.insert(range.begin() - strokeGeomSrc.cbegin(),
                         "flat out uint fShapeType;\n"
                         "out vec2 fouterUVCoord;\n"
                         "out vec2 finnerUVCoord;\n"
                         "flat out float fStrokeWidth;\n");

    range = ShaderUtils::getGLSLFunctionBounds(strokeGeomSrc, "emitShapeInfo");
    CHECK(!range.empty());
    strokeGeomSrc.insert(range.end() - strokeGeomSrc.cbegin() + 1,
                         "void emitCircleVertex(in int idx) {\n"
                         "  fLineJoin = gLineJoin[idx];\n"
                         "  fNormDistCoords = vec2(0);\n"
                         "  fIsCorner = 0;\n"
                         "  fPrimitiveId = gId[idx];\n"
                         "  fColor = gColor[idx];\n"
                         "\n"
                         "  fShapeType = gShapeType[idx];\n"
                         "  fouterUVCoord = gouterUVCoord[idx];\n"
                         "  finnerUVCoord = ginnerUVCoord[idx];\n"
                         "  fStrokeWidth = gStrokeWidth[idx];\n"
                         "  emitVertex(gl_in[idx].gl_Position.xy, vec2(0.5, 1.0));\n"
                         "}\n");

    strokeGeomSrc.insert(range.end() - strokeGeomSrc.cbegin() - 1,
                         "  fShapeType = gShapeType[1];\n"
                         "  fouterUVCoord = gouterUVCoord[1];\n"
                         "  finnerUVCoord = ginnerUVCoord[1];\n"
                         "  fStrokeWidth = gStrokeWidth[1];\n");

    range = ShaderUtils::getGLSLFunctionBounds(strokeGeomSrc, "main", false);
    CHECK(!range.empty());
    strokeGeomSrc.insert(range.end() - strokeGeomSrc.cbegin() - 1, "}\n");
    const std::string startstr = "if (gColor[1].a > 0.0) {";
    auto idx = strokeGeomSrc.find(startstr, range.begin() - strokeGeomSrc.cbegin());
    CHECK(idx != std::string::npos);
    strokeGeomSrc.insert(idx + startstr.length() + 1,
                         "  fShapeType = gShapeType[1];\n"
                         "  if (fShapeType == 0) { // this is a circle, so not doing polygonal line drawing\n"
                         "    emitCircleVertex(3);\n"
                         "    emitCircleVertex(2);\n"
                         "    emitCircleVertex(0);\n"
                         "    emitCircleVertex(1);\n"
                         "    EndPrimitive();\n"
                         "  } else {\n");

    std::string strokeFragSrc = LineTemplate_Frag::source;
    range = boost::find_first(strokeFragSrc, "// end input data");
    CHECK(!range.empty());
    strokeFragSrc.insert(range.begin() - strokeFragSrc.cbegin(),
                         "flat in uint fShapeType;\n"
                         "in vec2 fouterUVCoord;\n"
                         "in vec2 finnerUVCoord;\n"
                         "flat in float fStrokeWidth;\n"
                         "const float halfpi = 1.5707963267948966;\n");

    range = ShaderUtils::getGLSLFunctionBounds(strokeFragSrc, "main", false);
    CHECK(!range.empty());
    idx = strokeFragSrc.find("#if inTidEnum", range.begin() - strokeFragSrc.cbegin());
    CHECK(idx != std::string::npos);
    strokeFragSrc.insert(idx, "}\n");
    const std::string colorstr = "finalColor = fColor;";
    idx = strokeFragSrc.find(colorstr, range.begin() - strokeFragSrc.cbegin());
    CHECK(idx != std::string::npos);
    strokeFragSrc.insert(idx + colorstr.length() + 1,
                         "  if (fShapeType == 0) {\n"
                         "    float dist = distance(fouterUVCoord, vec2(0.5));\n"
                         "    float alpha = 1.0;\n"
                         "    if (fStrokeWidth < 3.0) {\n"
                         "      if (dist > 0.5) {\n"
                         "        alpha = 0.0;\n"
                         "      } else {\n"
                         "        dist = distance(finnerUVCoord, vec2(0.5));\n"
                         "        if (dist < 0.5) {\n"
                         "          alpha = 0.0;\n"
                         "        }\n"
                         "      }\n"
                         "    } else {\n"
                         "      float delta = fwidth(dist);\n"
                         "      alpha = 1.0 - smoothstep(0.5-delta, 0.5, dist);\n"
                         "      if (alpha == 1.0) {\n"
                         "        dist = distance(finnerUVCoord, vec2(0.5));\n"
                         "        delta = fwidth(dist);\n"
                         "        alpha = smoothstep(0.5-delta, 0.5, dist);\n"
                         "      }\n"
                         "    }\n"
                         "    if (alpha == 0.0) {\n"
                         "      discard;\n"
                         "    }\n"
                         "    finalColor.a *= alpha;\n"
                         "  } else {\n");

    lineShaders = {strokeVertSrc, strokeFragSrc, strokeGeomSrc};

    std::vector<BaseRenderProperty*> strokeProps = {&shape,
                                                    &x,
                                                    &x2,
                                                    &xc,
                                                    &y,
                                                    &y2,
                                                    &yc,
                                                    &width,
                                                    &height,
                                                    &strokeColor,
                                                    &strokeWidth,
                                                    &lineJoin,
                                                    &miterLimit};  // TODO(croot) : add z
    _buildShaderSrc(lineShaders, strokeProps);
    BaseMark::_updateShader(lineShaders[0], lineShaders[1]);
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
      itr.second.shaderPtr = rsrcMgr->createShader(
          ShaderUtils::addShaderExtensionAndPreprocessorInfo(fillShaders[0]),
          ShaderUtils::addShaderExtensionAndPreprocessorInfo(fillShaders[1]),
          fillShaders[2].length() ? ShaderUtils::addShaderExtensionAndPreprocessorInfo(fillShaders[2]) : "");
    } else {
      itr.second.shaderPtr.reset();
    }

    if (doStroke) {
      itr.second.strokeShaderPtr =
          rsrcMgr->createShader(ShaderUtils::addShaderExtensionAndPreprocessorInfo(lineShaders[0]),
                                ShaderUtils::addShaderExtensionAndPreprocessorInfo(lineShaders[1]),
                                ShaderUtils::addShaderExtensionAndPreprocessorInfo(lineShaders[2]));
    } else {
      itr.second.strokeShaderPtr.reset();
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
  const bool isStaticShape = isEnumExplicitlyDefined(shape);
  if (isStaticShape) {
    buildInstancedGeomData(
        renderer, rsrcMgr, gpuData.instancedGeomVboPtr, gpuData.instancedGeomIboPtr, geomFillData, geomStrokeData);

    CHECK(gpuData.instancedGeomVboPtr->getNumBufferLayouts() == 1);
    instancedAttrMap = {{{gpuData.instancedGeomVboPtr, gpuData.instancedGeomVboPtr->getBufferLayoutAtIndex(0)},
                         {{"x", "shapeposx"}, {"y", "shapeposy"}, {"u", "shapeu"}, {"v", "shapev"}}}};
  }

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

  if (isStaticShape) {
    gpuData.vaoPtr = rsrcMgr->createInstancingVertexArray(instancedAttrMap, attrMap, 1, gpuData.instancedGeomIboPtr);
  } else {
    gpuData.vaoPtr = rsrcMgr->createVertexArray(attrMap);
  }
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

  gpuData.strokeVaoPtr = rsrcMgr->createInstancingVertexArray(instancedAttrMap, attrMap, 1);
}

void SymbolMark::_bindUniformProperties(::Rendering::GL::Resources::GLShader* activeShader,
                                        const std::set<BaseRenderProperty*>& props,
                                        const bool isFillPass) {
  std::unordered_map<std::string, std::string> subroutines;

  // TODO(croot): create a static invalidKeyAttrName string on the class
  static const std::string invalidKeyAttrName = "invalidKey";
  if (key.hasVboPtr()) {
    if (activeShader->hasUniformAttribute(invalidKeyAttrName)) {
      GLint type = activeShader->getUniformAttributeGLType(invalidKeyAttrName);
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
    if (props.find(prop) != props.end() && activeShader->hasVertexAttribute(prop->getName())) {
      const ScaleRefShPtr& scalePtr = prop->getScaleReference();
      if (scalePtr != nullptr) {
        scalePtr->bindUniformsToRenderer(activeShader, subroutines, "_" + prop->getName());
      }
    }
  }

  for (auto prop : _uniformProps) {
    if (props.find(prop) != props.end() && activeShader->hasUniformAttribute(prop->getName())) {
      const ScaleRefShPtr& scalePtr = prop->getScaleReference();

      bool hasDensityAccumulator = false;
      if (scalePtr != nullptr) {
        scalePtr->bindUniformsToRenderer(activeShader, subroutines, "_" + prop->getName());
        hasDensityAccumulator = (scalePtr->getAccumulatorType() == AccumulatorType::DENSITY);
      }

      if (!hasDensityAccumulator || activeShader->hasUniformAttribute(prop->getName())) {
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

  float pivotx = (_posDimTypes.xType == CoordinateType::CENTER ? 0.0f : 0.5f);
  float pivoty = (_posDimTypes.yType == CoordinateType::CENTER ? 0.0f : 0.5f);

  ::Rendering::Colors::ColorType colorType;
  bool unpackColor;
  if (isFillPass) {
    colorType = fillColor.getColorType();
    unpackColor = fillColor.isColorPacked();
  } else {
    colorType = strokeColor.getColorType();
    unpackColor = strokeColor.isColorPacked();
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
  x.initGpuResources(ctx, usedGpus, unusedGpus);
  y.initGpuResources(ctx, usedGpus, unusedGpus);
  // TODO(croot): handle z
  width.initGpuResources(ctx, usedGpus, unusedGpus);
  height.initGpuResources(ctx, usedGpus, unusedGpus);
  id.initGpuResources(ctx, usedGpus, unusedGpus);
  fillColor.initGpuResources(ctx, usedGpus, unusedGpus);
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

  // now bind the shader

  // now draw symbols
  if (itr->second.shaderPtr) {
    CHECK(itr->second.vaoPtr);
    renderer->bindShader(itr->second.shaderPtr);
    renderer->bindVertexArray(itr->second.vaoPtr);

    _bindUniformProperties(itr->second.shaderPtr.get(), _fillProps, true);
    if (isEnumExplicitlyDefined(shape, gpuId)) {
      auto idx = shape.getUniformValue();
      itr->second.shaderPtr->setUniformAttribute("currShapeType", idx);
      renderer->drawInstancedIndexBuffers(
          GL_TRIANGLES, geomFillData[idx].firstIndex, geomFillData[idx].count, itr->second.vaoPtr->numInstances());
    } else {
      renderer->drawVertexBuffers(GL_POINTS, 0, itr->second.vaoPtr->numVertices());
    }
  }

  // now draw outlines
  if (itr->second.strokeShaderPtr) {
    CHECK(itr->second.strokeVaoPtr);

    // now bind the shader
    renderer->bindShader(itr->second.strokeShaderPtr);

    // set the viewport in the shader, the viewport is needed
    // to do screen-space line widths
    auto viewport = renderer->getViewport();
    itr->second.strokeShaderPtr->setUniformAttribute<int>("viewport.x", viewport.getXPos());
    itr->second.strokeShaderPtr->setUniformAttribute<int>("viewport.y", viewport.getYPos());
    itr->second.strokeShaderPtr->setUniformAttribute<int>("viewport.width", viewport.getWidth());
    itr->second.strokeShaderPtr->setUniformAttribute<int>("viewport.height", viewport.getHeight());

    // NOTE: the ibo will be bound with the vao object
    renderer->bindVertexArray(itr->second.strokeVaoPtr);
    _bindUniformProperties(itr->second.strokeShaderPtr.get(), _strokeProps, false);
    if (isEnumExplicitlyDefined(shape, gpuId)) {
      auto idx = shape.getUniformValue();
      itr->second.shaderPtr->setUniformAttribute("currShapeType", idx);
      renderer->drawInstancedVertexBuffers(GL_LINE_STRIP_ADJACENCY,
                                           geomStrokeData[idx].firstIndex,
                                           geomStrokeData[idx].count,
                                           itr->second.strokeVaoPtr->numInstances());
    } else {
      // TODO(croot): if a scale is being used, just traverse the shapes that are
      // actually used in the scale.
      // TODO(croot): do a pre-compute pass that will A) compute all the scales first
      // to avoid duplicating efforts in multiple passes and B) possibly sort by
      // shape type and draw instanced vertex buffers for each sorted shape (with associated
      // instance count). The latter sort and possibly shape counts could be done in
      // sql if we had a structured API
      for (int i = 0; i < static_cast<int>(SymbolShapeType::MAX_SHAPE_TYPE); ++i) {
        itr->second.strokeShaderPtr->setUniformAttribute("currShapeType", i);
        renderer->drawInstancedVertexBuffers(GL_LINE_STRIP_ADJACENCY,
                                             geomStrokeData[i].firstIndex,
                                             geomStrokeData[i].count,
                                             itr->second.strokeVaoPtr->numInstances());
      }
    }
  }

  return true;
}

bool SymbolMark::updateFromJSONObj(const rapidjson::Value& obj, const rapidjson::Pointer& objPath) {
  bool rtn = false;
  if (!_ctx->isJSONCacheUpToDate(_jsonPath, obj)) {
    BaseMark::_initFromJSONObj(obj, objPath, QueryDataTableBaseType::BASIC_VBO, false);
    _initPropertiesFromJSONObj(obj, objPath);
    _initGpuResources(_ctx.get(), false);
    rtn = true;
  } else if (_jsonPath != objPath) {
    // TODO(croot) - Bug! What if the cache is up-to-date, but the path has changed -- we need to update
    // the paths for this and all sub-objects that manage paths.
    // NOTE: We should never get in here since marks
    // are stored as an array but if we ever change the storage container
    // in the future (i.e. an unordered_map or the like), we'd reach this
    THROW_RUNTIME_EX(std::string(*this) + ": The cache for mark \"" + RapidJSONUtils::getPointerPath(objPath) +
                     "\" is up-to-date, but the path in the JSON has changed from " +
                     RapidJSONUtils::getPointerPath(_jsonPath) + " to " + RapidJSONUtils::getPointerPath(objPath) +
                     ", so the path caches need updating. This "
                     "has yet to be implemented.");
  }

  // TODO(croot): if the obj hasn't changed, but the path has, we need
  // to trickle that path change to all subobjects who cache their
  // json data. How should we handle this?
  _jsonPath = objPath;

  return rtn;
}

SymbolMark::operator std::string() const {
  return "SymbolMark " + to_string(_ctx->getUserWidgetIds());
}

}  // namespace QueryRenderer
