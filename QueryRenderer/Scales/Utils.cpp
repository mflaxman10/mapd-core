#include "Utils.h"
#include <GfxDriver/Colors/ColorHCL.h>
#include <GfxDriver/Colors/ColorHSL.h>
#include <GfxDriver/Colors/ColorLAB.h>
#include <GfxDriver/Colors/ColorRGBA.h>
#include <boost/any.hpp>
#include <type_traits>
#include "Scale.h"

namespace QueryRenderer {

using ::GfxDriver::Colors::ColorHCL;
using ::GfxDriver::Colors::ColorHSL;
using ::GfxDriver::Colors::ColorLAB;
using ::GfxDriver::Colors::ColorRGBA;

std::vector<std::string> getFieldsFromDataRef(const rapidjson::Value& obj,
                                              const QueryRendererContextShPtr& ctx,
                                              const QueryDataTableShPtr& tablePtr) {
  auto jsonDataPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(tablePtr);
  CHECK(jsonDataPtr);

  rapidjson::Value::ConstMemberIterator mitr;
  std::string fieldProp = "field", fieldsProp = "fields";
  RUNTIME_EX_ASSERT(
      ((mitr = obj.FindMember(fieldProp.c_str())) != obj.MemberEnd() &&
       mitr->value.IsString()) ||
          ((mitr = obj.FindMember(fieldsProp.c_str())) != obj.MemberEnd() &&
           mitr->value.IsArray() && mitr->value.Size()),
      RapidJSONUtils::getJsonParseErrorStr(
          ctx->getRenderSession(),
          obj,
          "data reference object must have a \"" + fieldProp + "\" (string) or \"" +
              fieldsProp + "\" (array of strings) property."));

  std::vector<std::string> columnNames;
  if (mitr->value.IsString()) {
    columnNames = {mitr->value.GetString()};
  } else {
    for (auto& item : mitr->value.GetArray()) {
      RUNTIME_EX_ASSERT(
          item.IsString(),
          RapidJSONUtils::getJsonParseErrorStr(
              ctx->getRenderSession(),
              obj,
              "All items in the \"" + fieldsProp + "\" property must be strings. Item " +
                  RapidJSONUtils::getObjAsString(item) + " is not a string."));
      columnNames.emplace_back(item.GetString());
    }
  }

  for (const auto& col : columnNames) {
    RUNTIME_EX_ASSERT(
        tablePtr->hasAttribute(col),
        RapidJSONUtils::getJsonParseErrorStr(
            ctx->getRenderSession(),
            obj,
            "Attribute \"" + col +
                "\" in the \"fields\" array does not exist in the data table \"" +
                jsonDataPtr->getName() + "\"."));
  }

  return columnNames;
}

namespace {
QueryDataType getDataTypeFromDataRefJSONObj(const JSONLocation& json_loc,
                                            const QueryRendererContextShPtr& ctx) {
  RUNTIME_EX_ASSERT(
      json_loc.isObject(),
      RapidJSONUtils::getJsonParseErrorStr(ctx->getRenderSession(),
                                           json_loc.getValueRef(),
                                           "data reference is not a JSON object."));

  const auto data_loc = json_loc.getMember(JSONSchema_v1::Scales::kDataProp);
  RUNTIME_EX_ASSERT(
      data_loc.isValid() && data_loc.isString(),
      RapidJSONUtils::getJsonParseErrorStr(
          ctx->getRenderSession(),
          (data_loc.isValid() ? data_loc.getValueRef() : json_loc.getValueRef()),
          "data reference object doesn't contain a \"" +
              std::string(JSONSchema_v1::Scales::kDataProp) + "\" string property."));
  std::string dataTableName = data_loc.getString();
  QueryDataTableShPtr tablePtr = ctx->getDataTable(dataTableName);
  RUNTIME_EX_ASSERT(tablePtr != nullptr,
                    RapidJSONUtils::getJsonParseErrorStr(
                        ctx->getRenderSession(),
                        data_loc.getValueRef(),
                        "data table \"" + dataTableName + "\" doesn't exist."));

  auto columnNames = getFieldsFromDataRef(json_loc.getValueRef(), ctx, tablePtr);
  CHECK(columnNames.size());

  auto rtntype = tablePtr->getAttributeType(columnNames[0]);
  for (size_t i = 1; i < columnNames.size(); ++i) {
    auto itemtype = tablePtr->getAttributeType(columnNames[i]);

    try {
      auto highertype = RapidJSONUtils::getHigherPriorityDataType(rtntype, itemtype);
      if (highertype != rtntype) {
        rtntype = highertype;
      }
    } catch (const std::runtime_error& e) {
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          ctx->getRenderSession(),
          data_loc.getValueRef(),
          "scale domain item at index " + std::to_string(i) +
              " has an incompatible type. " + to_string(rtntype) +
              " is not compatible with " + to_string(itemtype)));
    }
  }

  return rtntype;
}
}  // namespace

std::string getScaleNameFromJSONObj(const JSONLocation& json_loc) {
  RUNTIME_EX_ASSERT(json_loc.isObject(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        json_loc.getValueRef(), "scale items must be JSON objects."));

  const auto name_loc = json_loc.getMember(JSONSchema_v1::Scales::kNameProp);
  RUNTIME_EX_ASSERT(
      name_loc.isValid() && name_loc.isString(),
      RapidJSONUtils::getJsonParseErrorStr(
          name_loc.isValid() ? name_loc.getValueRef() : json_loc.getValueRef(),
          "scale objects must contain a \"" +
              std::string(JSONSchema_v1::Scales::kNameProp) + "\" string property."));

  return name_loc.getString();
}

ScaleType getScaleTypeFromJSONObj(const JSONLocation& json_loc) {
  // TODO(croot): expose default as a static attr.
  ScaleType rtn = ScaleType::LINEAR;

  RUNTIME_EX_ASSERT(json_loc.isObject(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        json_loc.getValueRef(), "scale items must be JSON objects."));

  const auto type_loc = json_loc.getMember(JSONSchema_v1::Scales::kTypeProp);
  if (type_loc.isValid()) {
    RUNTIME_EX_ASSERT(type_loc.isString(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          type_loc.getValueRef(),
                          "\"" + std::string(JSONSchema_v1::Scales::kTypeProp) +
                              "\" property in scale objects must be a string."));
    std::string strScaleType(type_loc.getString());
    if (strScaleType == "linear") {
      rtn = ScaleType::LINEAR;
    } else if (strScaleType == "log") {
      rtn = ScaleType::LOG;
    } else if (strScaleType == "pow") {
      rtn = ScaleType::POW;
    } else if (strScaleType == "sqrt") {
      rtn = ScaleType::SQRT;
    } else if (strScaleType == "ordinal") {
      rtn = ScaleType::ORDINAL;
    } else if (strScaleType == "quantize") {
      rtn = ScaleType::QUANTIZE;
    } else if (strScaleType == "threshold") {
      rtn = ScaleType::THRESHOLD;
    } else {
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          type_loc.getValueRef(),
          "scale type \"" + strScaleType + "\" is not a supported type."));
    }
  }

  return rtn;
}

QueryDataType getScaleDomainDataTypeFromJSONObj(const JSONLocation& json_loc,
                                                const QueryRendererContextShPtr& ctx,
                                                const ScaleType scaleType) {
  bool isObject = false;
  CHECK(ctx);

  // TODO(croot): expose "domain" as a const somewhere.
  const auto domain_loc = json_loc.getMember(JSONSchema_v1::Scales::kDomainProp);
  RUNTIME_EX_ASSERT(
      domain_loc.isValid() && ((isObject = domain_loc.isObject()) ||
                               (domain_loc.isArray() && domain_loc.size())),
      RapidJSONUtils::getJsonParseErrorStr(
          (domain_loc.isValid() ? domain_loc.getValueRef() : json_loc.getValueRef()),
          "\"" + std::string(JSONSchema_v1::Scales::kDomainProp) +
              "\" property for scales must exist and must be an object or an array."));

  QueryDataType domainType{QueryDataType::UINT};
  if (isObject) {
    domainType = getDataTypeFromDataRefJSONObj(domain_loc, ctx);
  } else {
    // TODO(croot): Probably need to have specific classes to correspond
    // to the different scales. For example, ordinal/categorical scales
    // can support strings for domain values. Others shouldn't.
    // Will allow all domains to accept all strings for now.

    AnyDataType domainAnyType, itemAnyType;
    size_t startIdx = 0;
    switch (scaleType) {
      case ScaleType::LOG:
      case ScaleType::SQRT:
      case ScaleType::POW:
        // TODO(croot): support float?
        domainAnyType.set(QueryDataType::DOUBLE, double(0));
        startIdx = 0;
        break;
      default: {
        const auto domain_item_loc = domain_loc[0];
        domainAnyType =
            RapidJSONUtils::getAnyDataFromJSONObj(domain_item_loc.getValueRef(), true);
        startIdx = 1;
      } break;
    }

    // If the domain is a single-value array, just take the type from the JSON obj
    domainType = domainAnyType.getType();
    for (size_t i = startIdx; i < domain_loc.size(); ++i) {
      const auto domain_item_loc = domain_loc[i];
      itemAnyType =
          RapidJSONUtils::getAnyDataFromJSONObj(domain_item_loc.getValueRef(), true);

      try {
        domainType =
            RapidJSONUtils::getHigherPriorityDataType(domainAnyType, itemAnyType);
        if (domainType != domainAnyType.getType()) {
          domainAnyType = itemAnyType;
        }
      } catch (const std::runtime_error& e) {
        THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
            ctx->getRenderSession(),
            domain_item_loc.getValueRef(),
            "scale domain item at index " + std::to_string(i) +
                " has an incompatible type. " + to_string(domainAnyType.getType()) +
                " is not compatible with " + to_string(itemAnyType.getType())));
      }
    }
  }

  auto accumType = getScaleAccumulatorTypeFromJSONObj(json_loc.getValueRef(), *ctx);
  if (accumType == AccumulatorType::DENSITY) {
    domainType =
        RapidJSONUtils::getHigherPriorityDataType(domainType, QueryDataType::FLOAT);
  }

  return domainType;
}

QueryDataType getScaleRangeDataTypeFromJSONObj(const JSONLocation& json_loc,
                                               const QueryRendererContextShPtr& ctx,
                                               const ScaleType scaleType) {
  bool isObject = false;
  bool isString;

  // TODO(croot): expose "range" as a const somewhere.
  const auto range_loc = json_loc.getMember(JSONSchema_v1::Scales::kRangeProp);
  RUNTIME_EX_ASSERT(
      range_loc.isValid() &&
          ((isObject = range_loc.isObject()) || (isString = range_loc.isString()) ||
           (range_loc.isArray() && range_loc.size())),
      RapidJSONUtils::getJsonParseErrorStr(
          (range_loc.isValid() ? range_loc.getValueRef() : json_loc.getValueRef()),
          "\"" + std::string(JSONSchema_v1::Scales::kRangeProp) +
              "\" property for scales must exist and must be an object or a string."));

  QueryDataType rangeType{QueryDataType::UINT};
  if (isObject) {
    rangeType = getDataTypeFromDataRefJSONObj(range_loc, ctx);
  } else if (isString) {
    std::string strVal = makeLowerCase(range_loc.getString());
    bool isWidthHeight;
    RUNTIME_EX_ASSERT(
        (isWidthHeight = strVal == "width" || strVal == "height") || strVal == "symbol",
        RapidJSONUtils::getJsonParseErrorStr(range_loc.getValueRef(),
                                             "invalid \"range\" string property for "
                                             "scales. Only string literals supported are "
                                             "\"width\", \"height\", and \"symbol\""));

    rangeType = (isWidthHeight ? QueryDataType::FLOAT : QueryDataType::SYMBOL_SHAPE_ENUM);
  } else {
    auto range_item_loc = range_loc[0];
    AnyDataType rangeAnyType =
                    RapidJSONUtils::getAnyDataFromJSONObj(range_item_loc.getValueRef()),
                itemAnyType;
    rangeType = rangeAnyType.getType();

    for (size_t i = 1; i < range_loc.size(); ++i) {
      range_item_loc = range_loc[i];
      itemAnyType = RapidJSONUtils::getAnyDataFromJSONObj(range_item_loc.getValueRef());

      try {
        rangeType = RapidJSONUtils::getHigherPriorityDataType(rangeAnyType, itemAnyType);
        if (rangeType != rangeAnyType.getType()) {
          rangeAnyType = itemAnyType;
        }
      } catch (const std::runtime_error& e) {
        THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
            range_item_loc.getValueRef(),
            "scale range item at index " + std::to_string(i) +
                " has an incompatible type. " + to_string(rangeAnyType.getType()) +
                " is not compatible with " + to_string(itemAnyType.getType())));
      }
    }
  }

  // TODO(croot): this should be more appropriately handled by a parser specific to each
  // scale type. Since a refactor regarding a decoupling of json parser and operators,
  // I'll leave save that for then rather than deal with it now.
  switch (scaleType) {
    case ScaleType::ORDINAL: {
      const auto default_loc = json_loc.getMember(JSONSchema_v1::Scales::kDefaultProp);
      if (default_loc.isValid()) {
        auto itemType = RapidJSONUtils::getDataTypeFromJSONObj(default_loc.getValueRef());
        RUNTIME_EX_ASSERT(
            areTypesCompatible(rangeType, itemType),
            RapidJSONUtils::getJsonParseErrorStr(
                ctx->getRenderSession(),
                default_loc.getValueRef(),
                "The scale of type " + to_string(scaleType) + " has a range of type " +
                    to_string(rangeType) + " which is not compatible with a \"" +
                    std::string(JSONSchema_v1::Scales::kDefaultProp) +
                    "\" property of type " + to_string(itemType) + "."));
        rangeType = RapidJSONUtils::getHigherPriorityDataType(rangeType, itemType);
      }
    }  // let pass thru to default case to check for nullValue
    default: {
      const auto null_value_loc =
          json_loc.getMember(JSONSchema_v1::Scales::kNullValueProp);
      if (null_value_loc.isValid()) {
        auto itemType =
            RapidJSONUtils::getDataTypeFromJSONObj(null_value_loc.getValueRef());
        RUNTIME_EX_ASSERT(
            areTypesCompatible(rangeType, itemType),
            RapidJSONUtils::getJsonParseErrorStr(
                ctx->getRenderSession(),
                null_value_loc.getValueRef(),
                "The scale of type " + to_string(scaleType) + " has a range of type " +
                    to_string(rangeType) + " which is not compatible with a \"" +
                    std::string(JSONSchema_v1::Scales::kNullValueProp) +
                    "\" property of type " + to_string(itemType) + "."));
        rangeType = RapidJSONUtils::getHigherPriorityDataType(rangeType, itemType);
      }
      break;
    }
  }

  return rangeType;
}

namespace {
template <typename DomainType, typename RangeType>
ScaleShPtr createScalePtr(const JSONLocation& json_loc,
                          const QueryRendererContextShPtr& ctx,
                          const QueryDataType domainType,
                          const QueryDataType rangeType,
                          const std::string& scaleName,
                          const ScaleType scaleType,
                          const ScaleInterpType interpType = ScaleInterpType::UNDEFINED) {
  switch (scaleType) {
    case ScaleType::LINEAR:
      return std::make_shared<LinearScale<DomainType, RangeType>>(json_loc.getValueRef(),
                                                                  json_loc.getPathRef(),
                                                                  ctx,
                                                                  domainType,
                                                                  rangeType,
                                                                  scaleName,
                                                                  interpType);
    case ScaleType::LOG: {
      // TODO(croot): support float?
      // NOTE: DomainType should have been validated before hand
      bool isValid = std::is_same<DomainType, double>::value;
      CHECK(isValid);
      return std::make_shared<LogScale<double, RangeType>>(json_loc.getValueRef(),
                                                           json_loc.getPathRef(),
                                                           ctx,
                                                           domainType,
                                                           rangeType,
                                                           scaleName,
                                                           interpType);
    }
    case ScaleType::POW: {
      // TODO(croot): support float?
      // NOTE: DomainType should have been validated before hand
      bool isValid = std::is_same<DomainType, double>::value;
      CHECK(isValid);
      return std::make_shared<PowScale<double, RangeType>>(json_loc.getValueRef(),
                                                           json_loc.getPathRef(),
                                                           ctx,
                                                           domainType,
                                                           rangeType,
                                                           scaleName,
                                                           interpType);
    }
    case ScaleType::SQRT: {
      // TODO(croot): support float?
      // NOTE: DomainType should have been validated before hand
      bool isValid = std::is_same<DomainType, double>::value;
      CHECK(isValid);
      return std::make_shared<SqrtScale<double, RangeType>>(json_loc.getValueRef(),
                                                            json_loc.getPathRef(),
                                                            ctx,
                                                            domainType,
                                                            rangeType,
                                                            scaleName,
                                                            interpType);
    }
    case ScaleType::ORDINAL:
      return std::make_shared<OrdinalScale<DomainType, RangeType>>(json_loc.getValueRef(),
                                                                   json_loc.getPathRef(),
                                                                   ctx,
                                                                   domainType,
                                                                   rangeType,
                                                                   scaleName);
    case ScaleType::QUANTIZE:
      return std::make_shared<QuantizeScale<DomainType, RangeType>>(
          json_loc.getValueRef(),
          json_loc.getPathRef(),
          ctx,
          domainType,
          rangeType,
          scaleName);
    case ScaleType::THRESHOLD:
      return std::make_shared<ThresholdScale<DomainType, RangeType>>(
          json_loc.getValueRef(),
          json_loc.getPathRef(),
          ctx,
          domainType,
          rangeType,
          scaleName);
    default:
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          json_loc.getValueRef(),
          "Scale type " + to_string(scaleType) + " is unsupported."));
  }

  return nullptr;
}

::GfxDriver::Colors::ColorType getColorTypeFromScaleInterpType(
    const ScaleInterpType interpType) {
  switch (interpType) {
    case ScaleInterpType::InterpolateRgb:
      return ::GfxDriver::Colors::ColorType::RGBA;
    case ScaleInterpType::InterpolateHsl:
    case ScaleInterpType::InterpolateHslLong:
      return ::GfxDriver::Colors::ColorType::HSL;
    case ScaleInterpType::InterpolateLab:
      return ::GfxDriver::Colors::ColorType::LAB;
    case ScaleInterpType::InterpolateHcl:
    case ScaleInterpType::InterpolateHclLong:
      return ::GfxDriver::Colors::ColorType::HCL;
    default:
      throw ::GfxDriver::RenderError("ScaleInterpType " +
                                     std::to_string(static_cast<int>(interpType)) +
                                     " is not a valid color interpolator");
  }

  return ::GfxDriver::Colors::ColorType::RGBA;
}
}  // namespace

std::pair<::GfxDriver::Colors::ColorType, ScaleInterpType>
getScaleRangeColorTypeFromJSONObj(const JSONLocation& json_loc) {
  ::GfxDriver::Colors::ColorType colorType = ::GfxDriver::Colors::ColorType::RGBA;

  CHECK(json_loc.isObject());
  const auto range_loc = json_loc.getMember(JSONSchema_v1::Scales::kRangeProp);
  CHECK(range_loc.isValid() && range_loc.isArray() && range_loc.size());

  const auto range_item_loc = range_loc[0];
  CHECK(range_item_loc.isString());

  auto interpType = getScaleInterpTypeFromJSONObj(json_loc.getValueRef());
  try {
    colorType = getColorTypeFromScaleInterpType(interpType);
  } catch (::GfxDriver::RenderError& err) {
    colorType =
        ::GfxDriver::Colors::getColorTypeFromColorString(range_item_loc.getString());
  }

  return std::make_pair(colorType, interpType);
}

AccumulatorType getScaleAccumulatorTypeFromJSONObj(const rapidjson::Value& obj,
                                                   const QueryRendererContext& ctx) {
  // TODO(croot): expose "accumulator" as a constant somewhere;
  static const std::string accumulatorStr = "accumulator";
  rapidjson::Value::ConstMemberIterator mitr;

  auto rtn = AccumulatorType::UNDEFINED;
  if ((mitr = obj.FindMember(accumulatorStr.c_str())) != obj.MemberEnd()) {
    QueryDataType itemType = RapidJSONUtils::getDataTypeFromJSONObj(mitr->value, true);

    RUNTIME_EX_ASSERT(
        itemType == QueryDataType::STRING,
        RapidJSONUtils::getJsonParseErrorStr(
            ctx.getRenderSession(), mitr->value, "scale accumulator must be a string."));

    std::string accumTypeStr(makeUpperCase(mitr->value.GetString()));

    if (accumTypeStr == "MIN") {
      rtn = AccumulatorType::MIN;
    } else if (accumTypeStr == "MAX") {
      rtn = AccumulatorType::MAX;
    } else if (accumTypeStr == "BLEND") {
      rtn = AccumulatorType::BLEND;
    } else if (accumTypeStr == "DENSITY") {
      rtn = AccumulatorType::DENSITY;
    } else if (accumTypeStr == "PCT") {
      rtn = AccumulatorType::PCT;
    } else {
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          ctx.getRenderSession(),
          mitr->value,
          "scale accumulator \"" + accumTypeStr +
              "\" is not a supported accumulation type."));
    }
  }

  return rtn;
}

namespace {
template <typename DomainType>
ScaleShPtr createRangeColorScalePtr(const JSONLocation& json_loc,
                                    const QueryRendererContextShPtr& ctx,
                                    const QueryDataType domainType,
                                    const QueryDataType rangeType,
                                    const std::string& scaleName,
                                    ScaleType scaleType) {
  CHECK(rangeType == QueryDataType::COLOR);
  ::GfxDriver::Colors::ColorType colorType;
  ScaleInterpType interpType;
  std::tie(colorType, interpType) = getScaleRangeColorTypeFromJSONObj(json_loc);

  switch (colorType) {
    case ::GfxDriver::Colors::ColorType::RGBA:
      return createScalePtr<DomainType, ColorRGBA>(
          json_loc, ctx, domainType, rangeType, scaleName, scaleType, interpType);
    case ::GfxDriver::Colors::ColorType::HSL:
      return createScalePtr<DomainType, ColorHSL>(
          json_loc, ctx, domainType, rangeType, scaleName, scaleType, interpType);
    case ::GfxDriver::Colors::ColorType::LAB:
      return createScalePtr<DomainType, ColorLAB>(
          json_loc, ctx, domainType, rangeType, scaleName, scaleType, interpType);
    case ::GfxDriver::Colors::ColorType::HCL:
      return createScalePtr<DomainType, ColorHCL>(
          json_loc, ctx, domainType, rangeType, scaleName, scaleType, interpType);
    default:
      THROW_RUNTIME_EX(
          "Unsupported color type: " + std::to_string(static_cast<int>(colorType)) +
          ". Cannot create scale with color range.");
  }
  return nullptr;
}

template <typename DomainType>
ScaleShPtr createRangeSymbolShapeEnumPtr(const JSONLocation& json_loc,
                                         const QueryRendererContextShPtr& ctx,
                                         const QueryDataType domainType,
                                         const QueryDataType rangeType,
                                         const std::string& scaleName,
                                         ScaleType scaleType) {
  CHECK(rangeType == QueryDataType::SYMBOL_SHAPE_ENUM);
  RUNTIME_EX_ASSERT(
      scaleType == ScaleType::ORDINAL || scaleType == ScaleType::THRESHOLD,
      "Symbol shapes can only be used as the range for ordinal or threshold scales.");
  return createScalePtr<DomainType, unsigned int>(
      json_loc, ctx, domainType, rangeType, scaleName, scaleType);
}

template <typename RangeType>
ScaleShPtr createDomainColorScalePtr(const JSONLocation& json_loc,
                                     const QueryRendererContextShPtr& ctx,
                                     const QueryDataType domainType,
                                     const QueryDataType rangeType,
                                     const std::string& scaleName,
                                     ScaleType scaleType) {
  CHECK(domainType == QueryDataType::COLOR);
  const auto domain_loc = json_loc.getMember(JSONSchema_v1::Scales::kDomainProp);
  CHECK(domain_loc.isValid() && domain_loc.isArray() && domain_loc.size());

  const auto domain_item_loc = domain_loc[0];
  CHECK(domain_loc.isString());
  auto colorType =
      ::GfxDriver::Colors::getColorTypeFromColorString(domain_loc.getString());
  switch (colorType) {
    case ::GfxDriver::Colors::ColorType::RGBA:
      return createScalePtr<ColorRGBA, RangeType>(
          json_loc, ctx, domainType, rangeType, scaleName, scaleType);
    case ::GfxDriver::Colors::ColorType::HSL:
      return createScalePtr<ColorHSL, RangeType>(
          json_loc, ctx, domainType, rangeType, scaleName, scaleType);
    case ::GfxDriver::Colors::ColorType::LAB:
      return createScalePtr<ColorLAB, RangeType>(
          json_loc, ctx, domainType, rangeType, scaleName, scaleType);
    case ::GfxDriver::Colors::ColorType::HCL:
      return createScalePtr<ColorHCL, RangeType>(
          json_loc, ctx, domainType, rangeType, scaleName, scaleType);
    default:
      THROW_RUNTIME_EX(
          "Unsupported color type: " + std::to_string(static_cast<int>(colorType)) +
          ". Cannot create scale with color range.");
  }
  return nullptr;
}
}  // namespace

ScaleShPtr createScale(const JSONLocation& json_loc,
                       const QueryRendererContextShPtr& ctx,
                       const std::string& name,
                       ScaleType type) {
  std::string scaleName(name);
  if (!scaleName.length()) {
    scaleName = getScaleNameFromJSONObj(json_loc);
  }

  RUNTIME_EX_ASSERT(scaleName.length() > 0,
                    RapidJSONUtils::getJsonParseErrorStr(
                        json_loc.getValueRef(), "Scales must have a \"name\" property"));

  ScaleType scaleType(type);
  if (scaleType == ScaleType::UNDEFINED) {
    scaleType = getScaleTypeFromJSONObj(json_loc);
  }

  RUNTIME_EX_ASSERT(
      scaleType != ScaleType::UNDEFINED,
      RapidJSONUtils::getJsonParseErrorStr(
          json_loc.getValueRef(), "Scale type for \"" + scaleName + "\" is undefined."));

  rapidjson::Value::ConstMemberIterator itr;

  QueryDataType domainType = getScaleDomainDataTypeFromJSONObj(json_loc, ctx, scaleType);
  QueryDataType rangeType = getScaleRangeDataTypeFromJSONObj(json_loc, ctx, scaleType);

  RUNTIME_EX_ASSERT(
      isScaleDomainCompatible(scaleType, domainType),
      RapidJSONUtils::getJsonParseErrorStr(json_loc.getValueRef(),
                                           "Domain type " + to_string(domainType) +
                                               " is not supported for a " +
                                               to_string(scaleType) + " scale."));

  RUNTIME_EX_ASSERT(
      isScaleRangeCompatible(scaleType, rangeType),
      RapidJSONUtils::getJsonParseErrorStr(json_loc.getValueRef(),
                                           "Range type " + to_string(domainType) +
                                               " is not supported for a " +
                                               to_string(scaleType) + " scale."));

  switch (domainType) {
    case QueryDataType::UINT:
      switch (rangeType) {
        case QueryDataType::UINT:
          return createScalePtr<unsigned int, unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT:
          return createScalePtr<unsigned int, int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::FLOAT:
          return createScalePtr<unsigned int, float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::UINT64:
          return createScalePtr<unsigned int, uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT64:
          return createScalePtr<unsigned int, int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::DOUBLE:
          return createScalePtr<unsigned int, double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::COLOR:
          return createRangeColorScalePtr<unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          return createRangeSymbolShapeEnumPtr<unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              json_loc.getValueRef(),
              "range type is unsupported: " +
                  std::to_string(static_cast<int>(rangeType))));
      }
    case QueryDataType::INT:
      switch (rangeType) {
        case QueryDataType::UINT:
          return createScalePtr<int, unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT:
          return createScalePtr<int, int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::FLOAT:
          return createScalePtr<int, float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::UINT64:
          return createScalePtr<int, uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT64:
          return createScalePtr<int, int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::DOUBLE:
          return createScalePtr<int, double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::COLOR:
          return createRangeColorScalePtr<int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          return createRangeSymbolShapeEnumPtr<int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              json_loc.getValueRef(),
              "range type is unsupported: " +
                  std::to_string(static_cast<int>(rangeType))));
      }
    case QueryDataType::UINT64:
      switch (rangeType) {
        case QueryDataType::UINT:
          return createScalePtr<uint64_t, unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT:
          return createScalePtr<uint64_t, int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::FLOAT:
          return createScalePtr<uint64_t, float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::UINT64:
          return createScalePtr<uint64_t, uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT64:
          return createScalePtr<uint64_t, int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::DOUBLE:
          return createScalePtr<uint64_t, double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::COLOR:
          return createRangeColorScalePtr<uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          return createRangeSymbolShapeEnumPtr<uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              json_loc.getValueRef(),
              "range type is unsupported: " +
                  std::to_string(static_cast<int>(rangeType))));
      }
    case QueryDataType::INT64:
      switch (rangeType) {
        case QueryDataType::UINT:
          return createScalePtr<int64_t, unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT:
          return createScalePtr<int64_t, int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::FLOAT:
          return createScalePtr<int64_t, float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::UINT64:
          return createScalePtr<int64_t, uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT64:
          return createScalePtr<int64_t, int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::DOUBLE:
          return createScalePtr<int64_t, double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::COLOR:
          return createRangeColorScalePtr<int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          return createRangeSymbolShapeEnumPtr<int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              json_loc.getValueRef(),
              "range type is unsupported: " +
                  std::to_string(static_cast<int>(rangeType))));
      }
    case QueryDataType::FLOAT:
      switch (rangeType) {
        case QueryDataType::UINT:
          return createScalePtr<float, unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT:
          return createScalePtr<float, int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::FLOAT:
          return createScalePtr<float, float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::UINT64:
          return createScalePtr<float, uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT64:
          return createScalePtr<float, int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::DOUBLE:
          return createScalePtr<float, double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::COLOR:
          return createRangeColorScalePtr<float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          return createRangeSymbolShapeEnumPtr<float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              json_loc.getValueRef(),
              "range type is unsupported: " +
                  std::to_string(static_cast<int>(rangeType))));
      }
    case QueryDataType::DOUBLE:
      switch (rangeType) {
        case QueryDataType::UINT:
          return createScalePtr<double, unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT:
          return createScalePtr<double, int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::FLOAT:
          return createScalePtr<double, float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::UINT64:
          return createScalePtr<double, uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT64:
          return createScalePtr<double, int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::DOUBLE:
          return createScalePtr<double, double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::COLOR:
          return createRangeColorScalePtr<double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          return createRangeSymbolShapeEnumPtr<double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              json_loc.getValueRef(),
              "range type is unsupported: " +
                  std::to_string(static_cast<int>(rangeType))));
      }
    case QueryDataType::COLOR:
      switch (rangeType) {
        case QueryDataType::UINT:
          return createDomainColorScalePtr<unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT:
          return createDomainColorScalePtr<int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::FLOAT:
          return createDomainColorScalePtr<float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::UINT64:
          return createDomainColorScalePtr<uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT64:
          return createDomainColorScalePtr<int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::DOUBLE:
          return createDomainColorScalePtr<double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::COLOR:
          return createRangeColorScalePtr<ColorRGBA>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          RUNTIME_EX_ASSERT(
              scaleType == ScaleType::ORDINAL,
              "Symbol shapes can only be used as the range for ordinal scales.");
          return createDomainColorScalePtr<unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              json_loc.getValueRef(),
              "range type is unsupported: " +
                  std::to_string(static_cast<int>(rangeType))));
      }
    case QueryDataType::STRING:
      switch (rangeType) {
        case QueryDataType::UINT:
          return createScalePtr<std::string, unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT:
          return createScalePtr<std::string, int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::FLOAT:
          return createScalePtr<std::string, float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::UINT64:
          return createScalePtr<std::string, uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT64:
          return createScalePtr<std::string, int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::DOUBLE:
          return createScalePtr<std::string, double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::COLOR:
          return createRangeColorScalePtr<std::string>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          return createRangeSymbolShapeEnumPtr<std::string>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              json_loc.getValueRef(),
              "range type is unsupported: " +
                  std::to_string(static_cast<int>(rangeType))));
      }
    case QueryDataType::BOOL:
      // NOTE: using unsigned ints for booleans. Doing this shouldn't be too wasteful
      // memory-wise as the domains/ranges of any boolean type scale should be no more
      // than two. Ultimately using unsigned ints for 2 reasons:
      // 1) the inability to get a bool pointer for std::vector<bool>
      //    (i.e. bool* boolptr = &boolvec[0]; // this results in errors)
      // 2) although glsl supports a bool type, setting a uniform boolean array
      //    requires using the glUniform{2|3|4}{f|i|ui}, which means the booleans need
      //    to be stored in 32-bit registers when passed as uniforms
      // TODO(croot): one way to possibly avert doing this is to use a
      // ScaleDomainRangeData class template specialization for booleans
      switch (rangeType) {
        case QueryDataType::UINT:
          return createScalePtr<unsigned int, unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT:
          return createScalePtr<unsigned int, int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::FLOAT:
          return createScalePtr<unsigned int, float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::UINT64:
          return createScalePtr<unsigned int, uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT64:
          return createScalePtr<unsigned int, int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::DOUBLE:
          return createScalePtr<unsigned int, double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::COLOR:
          return createRangeColorScalePtr<unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          return createRangeSymbolShapeEnumPtr<unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              json_loc.getValueRef(),
              "range type is unsupported: " +
                  std::to_string(static_cast<int>(rangeType))));
      }
    case QueryDataType::SYMBOL_SHAPE_ENUM:
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          json_loc.getValueRef(), "Symbol shapes are not supported as domain values."));
    default:
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          json_loc.getValueRef(), "domain type is unsupported."));
  }
  CHECK(false);
  return nullptr;
}

bool isScaleDomainCompatible(const ScaleType scaleType, const QueryDataType domainType) {
  // TODO(croot): put this in the scale classes? It's easier to do here because
  // otherwise we'd have to do template specializations, which would require a lot
  // of extra code, so keeping here for now.
  switch (scaleType) {
    case ScaleType::LOG:
    case ScaleType::POW:
    case ScaleType::SQRT:
      return (domainType == QueryDataType::DOUBLE || domainType == QueryDataType::FLOAT);
    case ScaleType::QUANTIZE:
    case ScaleType::THRESHOLD:
      return (domainType == QueryDataType::UINT || domainType == QueryDataType::INT ||
              domainType == QueryDataType::UINT64 || domainType == QueryDataType::INT64 ||
              domainType == QueryDataType::FLOAT || domainType == QueryDataType::DOUBLE);
    default:
      return true;
  }

  return true;
}

bool isScaleRangeCompatible(const ScaleType scaleType, const QueryDataType rangeType) {
  return true;
}

bool areTypesCompatible(const QueryDataType srcType, const QueryDataType inType) {
  if (srcType == inType) {
    return true;
  }

  switch (srcType) {
    case QueryDataType::UINT:
    case QueryDataType::INT:
    case QueryDataType::FLOAT:
      return (inType == QueryDataType::UINT || inType == QueryDataType::INT ||
              inType == QueryDataType::FLOAT);
    case QueryDataType::UINT64:
    case QueryDataType::INT64:
    case QueryDataType::DOUBLE:
      return (inType == QueryDataType::UINT || inType == QueryDataType::INT ||
              inType == QueryDataType::FLOAT || inType == QueryDataType::UINT64 ||
              inType == QueryDataType::INT64 || inType == QueryDataType::DOUBLE);
    default:
      return false;
  }
}

bool areTypesCompatible(const std::type_info& srcType, const std::type_info& inType) {
  return areTypesCompatible(convertTypeIdToDataType(srcType),
                            convertTypeIdToDataType(inType));
}

QueryDataType convertTypeIdToDataType(const std::type_info& srcTypeId) {
  if (srcTypeId == typeid(int)) {
    return QueryDataType::INT;
  } else if (srcTypeId == typeid(unsigned int)) {
    return QueryDataType::UINT;
  } else if (srcTypeId == typeid(float)) {
    return QueryDataType::FLOAT;
  } else if (srcTypeId == typeid(int64_t)) {
    return QueryDataType::INT64;
  } else if (srcTypeId == typeid(uint64_t)) {
    return QueryDataType::UINT64;
  } else if (srcTypeId == typeid(double)) {
    return QueryDataType::DOUBLE;
  } else if (srcTypeId == typeid(::GfxDriver::Colors::ColorRGBA)) {
    return QueryDataType::COLOR;
  } else if (srcTypeId == typeid(::GfxDriver::Colors::ColorHSL)) {
    return QueryDataType::COLOR;
  } else if (srcTypeId == typeid(::GfxDriver::Colors::ColorLAB)) {
    return QueryDataType::COLOR;
  } else if (srcTypeId == typeid(::GfxDriver::Colors::ColorHCL)) {
    return QueryDataType::COLOR;
  } else {
    THROW_RUNTIME_EX("Type id: " + std::string(srcTypeId.name()) +
                     " cannot be converted to a QueryDataType");
  }
  return QueryDataType::INT;
}

template <typename C0, typename C1, typename C2, typename C3>
static C0 convertColorType(const QueryDataType type, const boost::any& value) {
  RUNTIME_EX_ASSERT(type == QueryDataType::COLOR,
                    "Converting " + to_string(type) + " to a " +
                        std::string(typeid(C0).name()) + " is unsupported.");

  C0 rtn;
  try {
    rtn = boost::any_cast<C0>(value);
  } catch (const boost::bad_any_cast&) {
    try {
      auto c1 = boost::any_cast<C1>(value);
      convertColor(c1, rtn);
    } catch (const boost::bad_any_cast&) {
      try {
        auto c2 = boost::any_cast<C2>(value);
        convertColor(c2, rtn);
      } catch (const boost::bad_any_cast&) {
        auto c3 = boost::any_cast<C3>(value);
        convertColor(c3, rtn);
      }
    }
  }

  return rtn;
}

template <>
ColorRGBA convertType(const QueryDataType type,
                      const boost::any& value,
                      const bool ignore_null) {
  return convertColorType<ColorRGBA, ColorHSL, ColorLAB, ColorHCL>(type, value);
}

template <>
ColorHSL convertType(const QueryDataType type,
                     const boost::any& value,
                     const bool ignore_null) {
  return convertColorType<ColorHSL, ColorRGBA, ColorLAB, ColorHCL>(type, value);
}

template <>
ColorLAB convertType(const QueryDataType type,
                     const boost::any& value,
                     const bool ignore_null) {
  return convertColorType<ColorLAB, ColorRGBA, ColorHSL, ColorHCL>(type, value);
}

template <>
ColorHCL convertType(const QueryDataType type,
                     const boost::any& value,
                     const bool ignore_null) {
  return convertColorType<ColorHCL, ColorRGBA, ColorHSL, ColorLAB>(type, value);
}

}  // namespace QueryRenderer
