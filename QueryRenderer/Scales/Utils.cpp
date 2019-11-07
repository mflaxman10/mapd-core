#include "Utils.h"

#include "../Data/BaseQueryDataTable.h"
#include "../QueryRendererContext.h"
#include "../Utils/StringUtils.h"

#include <boost/algorithm/string/join.hpp>

namespace QueryRenderer {

using ::GfxDriver::ColorHCL;
using ::GfxDriver::ColorHSL;
using ::GfxDriver::ColorLAB;
using ::GfxDriver::ColorRGBA;

std::vector<std::string> getFieldsFromDataRef(const JSONLocation& data_loc,
                                              const QueryRendererContext& ctx,
                                              const QueryDataTableShPtr& tablePtr) {
  auto jsonDataPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(tablePtr);
  CHECK(jsonDataPtr);

  JSONLocation field_loc;
  RUNTIME_EX_ASSERT(
      ((field_loc = data_loc.getMember(JSONSchema_v1::Scales::kFieldProp)).isValid() &&
       field_loc.isString()) ||
          ((field_loc = data_loc.getMember(JSONSchema_v1::Scales::kFieldsProp))
               .isValid() &&
           field_loc.isArray() && field_loc.size()),
      RapidJSONUtils::createJsonParseError(
          field_loc.isValid() ? field_loc : data_loc,
          "Data reference object must have a \"" +
              std::string(JSONSchema_v1::Scales::kFieldProp) + "\" (string) or \"" +
              std::string(JSONSchema_v1::Scales::kFieldsProp) +
              "\" (array of strings) property."));

  std::vector<std::string> columnNames;
  if (field_loc.isString()) {
    columnNames = {field_loc.getString()};
  } else {
    for (size_t i = 0; i < field_loc.size(); ++i) {
      const auto field_item_loc = field_loc[i];
      RUNTIME_EX_ASSERT(
          field_item_loc.isString(),
          RapidJSONUtils::createJsonParseError(
              field_item_loc,
              "All items in the \"" + std::string(JSONSchema_v1::Scales::kFieldsProp) +
                  "\" property must be strings."));
      const std::string col_name = field_item_loc.getString();
      RUNTIME_EX_ASSERT(tablePtr->hasAttribute(col_name),
                        RapidJSONUtils::createJsonParseError(
                            field_item_loc,
                            "\"" + col_name + "\" does not exist in the data table \"" +
                                jsonDataPtr->getName() + "\"."));
      columnNames.emplace_back(field_item_loc.getString());
    }
  }

  return columnNames;
}

namespace {
QueryDataType getDataTypeFromDataRefJSONObj(const JSONLocation& json_loc,
                                            const QueryRendererContext& ctx) {
  RUNTIME_EX_ASSERT(json_loc.isObject(),
                    RapidJSONUtils::createJsonParseError(
                        json_loc, "Data reference is not a JSON object."));

  const auto data_loc = json_loc.getMember(JSONSchema_v1::Scales::kDataProp);
  RUNTIME_EX_ASSERT(
      data_loc.isValid() && data_loc.isString(),
      RapidJSONUtils::createJsonParseError(
          (data_loc.isValid() ? data_loc : json_loc),
          "Data reference object doesn't contain a \"" +
              std::string(JSONSchema_v1::Scales::kDataProp) + "\" string property."));
  std::string dataTableName = data_loc.getString();
  QueryDataTableShPtr tablePtr = ctx.getDataTable(dataTableName);
  RUNTIME_EX_ASSERT(tablePtr != nullptr,
                    RapidJSONUtils::createJsonParseError(
                        data_loc, "Data table \"" + dataTableName + "\" doesn't exist."));

  auto columnNames = getFieldsFromDataRef(json_loc, ctx, tablePtr);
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
      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
          data_loc,
          "Scale domain item at index " + std::to_string(i) +
              " has an incompatible type. " + to_string(rtntype) +
              " is not compatible with " + to_string(itemtype)));
    }
  }

  return rtntype;
}
}  // namespace

std::string getScaleNameFromJSONObj(const JSONLocation& json_loc) {
  RUNTIME_EX_ASSERT(json_loc.isObject(),
                    RapidJSONUtils::createJsonParseError(
                        json_loc, "Scale items must be JSON objects."));

  const auto name_loc = json_loc.getMember(JSONSchema_v1::Scales::kNameProp);
  RUNTIME_EX_ASSERT(
      name_loc.isValid() && name_loc.isString(),
      RapidJSONUtils::createJsonParseError(
          name_loc.isValid() ? name_loc : json_loc,
          "Scale objects must contain a \"" +
              std::string(JSONSchema_v1::Scales::kNameProp) + "\" string property."));

  return name_loc.getString();
}

ScaleType getScaleTypeFromJSONObj(const JSONLocation& json_loc) {
  // TODO(croot): expose default as a static attr.
  ScaleType rtn = ScaleType::kLinear;

  RUNTIME_EX_ASSERT(json_loc.isObject(),
                    RapidJSONUtils::createJsonParseError(
                        json_loc, "Scale items must be JSON objects."));

  const auto type_loc = json_loc.getMember(JSONSchema_v1::Scales::kTypeProp);
  if (type_loc.isValid()) {
    RUNTIME_EX_ASSERT(type_loc.isString(),
                      RapidJSONUtils::createJsonParseError(
                          type_loc,
                          "\"" + std::string(JSONSchema_v1::Scales::kTypeProp) +
                              "\" property in scale objects must be a string."));
    std::string strScaleType(type_loc.getString());
    if (strScaleType == "linear") {
      rtn = ScaleType::kLinear;
    } else if (strScaleType == "log") {
      rtn = ScaleType::kLog;
    } else if (strScaleType == "pow") {
      rtn = ScaleType::kPow;
    } else if (strScaleType == "sqrt") {
      rtn = ScaleType::kSqrt;
    } else if (strScaleType == "ordinal") {
      rtn = ScaleType::kOrdinal;
    } else if (strScaleType == "quantize") {
      rtn = ScaleType::kQuantize;
    } else if (strScaleType == "threshold") {
      rtn = ScaleType::kThreshold;
    } else {
      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
          type_loc, "Scale type \"" + strScaleType + "\" is not a supported type."));
    }
  }

  return rtn;
}

QueryDataType getScaleDomainDataTypeFromJSONObj(const JSONLocation& json_loc,
                                                const QueryRendererContext& ctx,
                                                const ScaleType scaleType) {
  bool isObject = false;

  // TODO(croot): expose "domain" as a const somewhere.
  const auto domain_loc = json_loc.getMember(JSONSchema_v1::Scales::kDomainProp);
  RUNTIME_EX_ASSERT(domain_loc.isValid() && ((isObject = domain_loc.isObject()) ||
                                             (domain_loc.isArray() && domain_loc.size())),
                    RapidJSONUtils::createJsonParseError(
                        (domain_loc.isValid() ? domain_loc : json_loc),
                        "\"" + std::string(JSONSchema_v1::Scales::kDomainProp) +
                            "\" property for scales must exist "
                            "and must be an object or an array."));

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
      case ScaleType::kLog:
      case ScaleType::kSqrt:
      case ScaleType::kPow:
        // TODO(croot): support float?
        domainAnyType.set(QueryDataType::DOUBLE, double(0));
        startIdx = 0;
        break;
      default: {
        const auto domain_item_loc = domain_loc[0];
        domainAnyType = RapidJSONUtils::getAnyDataFromJSONObj(domain_item_loc, true);
        startIdx = 1;
        break;
      }
    }

    // If the domain is a single-value array, just take the type from the JSON obj
    domainType = domainAnyType.getType();
    for (size_t i = startIdx; i < domain_loc.size(); ++i) {
      const auto domain_item_loc = domain_loc[i];
      itemAnyType = RapidJSONUtils::getAnyDataFromJSONObj(domain_item_loc, true);

      try {
        domainType =
            RapidJSONUtils::getHigherPriorityDataType(domainAnyType, itemAnyType);
        if (domainType != domainAnyType.getType()) {
          domainAnyType = itemAnyType;
        }
      } catch (const std::runtime_error& e) {
        THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
            domain_item_loc,
            "Scale domain item at index " + std::to_string(i) +
                " has an incompatible type. " + to_string(domainAnyType.getType()) +
                " is not compatible with " + to_string(itemAnyType.getType())));
      }
    }
  }

  auto accumType = getScaleAccumulatorTypeFromJSONObj(json_loc);
  if (accumType == AccumulatorType::kDensity) {
    domainType =
        RapidJSONUtils::getHigherPriorityDataType(domainType, QueryDataType::FLOAT);
  }

  return domainType;
}

QueryDataType getScaleRangeDataTypeFromJSONObj(const JSONLocation& json_loc,
                                               const QueryRendererContext& ctx,
                                               const ScaleType scaleType) {
  bool isObject = false;
  bool isString;

  const auto range_loc = json_loc.getMember(JSONSchema_v1::Scales::kRangeProp);
  RUNTIME_EX_ASSERT(
      range_loc.isValid() &&
          ((isObject = range_loc.isObject()) || (isString = range_loc.isString()) ||
           (range_loc.isArray() && range_loc.size())),
      RapidJSONUtils::createJsonParseError(
          (range_loc.isValid() ? range_loc : json_loc),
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
        RapidJSONUtils::createJsonParseError(
            range_loc,
            "Invalid \"" + std::string(JSONSchema_v1::Scales::kRangeProp) +
                "\" string property for "
                "scales. Only string literals supported are "
                "\"width\", \"height\", and \"symbol\""));

    rangeType = (isWidthHeight ? QueryDataType::FLOAT : QueryDataType::SYMBOL_SHAPE_ENUM);
  } else {
    auto range_item_loc = range_loc[0];
    AnyDataType rangeAnyType = RapidJSONUtils::getAnyDataFromJSONObj(range_item_loc),
                itemAnyType;
    rangeType = rangeAnyType.getType();

    for (size_t i = 1; i < range_loc.size(); ++i) {
      range_item_loc = range_loc[i];
      itemAnyType = RapidJSONUtils::getAnyDataFromJSONObj(range_item_loc);

      try {
        rangeType = RapidJSONUtils::getHigherPriorityDataType(rangeAnyType, itemAnyType);
        if (rangeType != rangeAnyType.getType()) {
          rangeAnyType = itemAnyType;
        }
      } catch (const std::runtime_error& e) {
        THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
            range_item_loc,
            "Scale range item at index " + std::to_string(i) +
                " has an incompatible type. " + to_string(rangeAnyType.getType()) +
                " is not compatible with " + to_string(itemAnyType.getType())));
      }
    }
  }

  // TODO(croot): this should be more appropriately handled by a parser specific to each
  // scale type. Since a refactor regarding a decoupling of json parser and operators,
  // I'll leave save that for then rather than deal with it now.
  switch (scaleType) {
    case ScaleType::kOrdinal: {
      const auto default_loc = json_loc.getMember(JSONSchema_v1::Scales::kDefaultProp);
      if (default_loc.isValid()) {
        auto itemType = RapidJSONUtils::getDataTypeFromJSONObj(default_loc);
        RUNTIME_EX_ASSERT(
            areTypesCompatible(rangeType, itemType),
            RapidJSONUtils::createJsonParseError(
                default_loc,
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
        auto itemType = RapidJSONUtils::getDataTypeFromJSONObj(null_value_loc);
        RUNTIME_EX_ASSERT(
            areTypesCompatible(rangeType, itemType),
            RapidJSONUtils::createJsonParseError(
                null_value_loc,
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
::GfxDriver::ColorType getColorTypeFromScaleInterpType(const ScaleInterpType interpType) {
  switch (interpType) {
    case ScaleInterpType::kRgb:
      return ::GfxDriver::ColorType::RGBA;
    case ScaleInterpType::kHsl:
    case ScaleInterpType::kHslLong:
      return ::GfxDriver::ColorType::HSL;
    case ScaleInterpType::kLab:
      return ::GfxDriver::ColorType::LAB;
    case ScaleInterpType::kHcl:
    case ScaleInterpType::kHclLong:
      return ::GfxDriver::ColorType::HCL;
    case ScaleInterpType::kUndefined:
      return ::GfxDriver::ColorType::INVALID;
  }
  return ::GfxDriver::ColorType::INVALID;
}
}  // namespace

ScaleInterpType getScaleInterpTypeFromJSONObj(const JSONLocation& json_loc) {
  CHECK(json_loc.isValid() && json_loc.isObject())
      << RapidJSONUtils::getPointerPath(json_loc.getPathRef());
  auto interp_loc = json_loc.getMember(JSONSchema_v1::Scales::kInterpolatorProp);
  if (!interp_loc.isValid()) {
    return ScaleInterpType::kUndefined;
  }

  RUNTIME_EX_ASSERT(
      interp_loc.isString(),
      RapidJSONUtils::createJsonParseError(
          interp_loc,
          "Scale interpolators must be a string of one of the following: [" +
              boost::algorithm::join(getScaleInterpTypes(), ", ") + "]"));

  const auto strVal = std::string(interp_loc.getString());
  static std::vector<std::regex> interpRegex;
  if (!interpRegex.size()) {
    auto interpStrings = getScaleInterpTypes();
    for (auto& interpStr : interpStrings) {
      interpRegex.emplace_back("^\\s*" + interpStr + "\\s*$",
                               std::regex_constants::icase);
    }
  }

  for (size_t i = 0; i < interpRegex.size(); ++i) {
    if (std::regex_match(strVal, interpRegex[i])) {
      return static_cast<ScaleInterpType>(i);
    }
  }

  THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
      interp_loc,
      "Interpolator \"" + strVal +
          "\" is not a supported interpolator type. Supported validators are [" +
          boost::algorithm::join(getScaleInterpTypes(), ", ") + "]"));
  return ScaleInterpType::kUndefined;
}

std::pair<::GfxDriver::ColorType, ScaleInterpType> getScaleRangeColorTypeFromJSONObj(
    const JSONLocation& json_loc) {
  ::GfxDriver::ColorType colorType = ::GfxDriver::ColorType::RGBA;

  CHECK(json_loc.isObject());
  const auto range_loc = json_loc.getMember(JSONSchema_v1::Scales::kRangeProp);
  CHECK(range_loc.isValid() && range_loc.isArray() && range_loc.size());

  const auto range_item_loc = range_loc[0];
  CHECK(range_item_loc.isString());

  auto interpType = getScaleInterpTypeFromJSONObj(json_loc);
  colorType = getColorTypeFromScaleInterpType(interpType);
  if (colorType == ::GfxDriver::ColorType::INVALID) {
    colorType = ::GfxDriver::getColorTypeFromColorString(range_item_loc.getString());
  }

  return std::make_pair(colorType, interpType);
}

AccumulatorType getScaleAccumulatorTypeFromJSONObj(const JSONLocation& json_loc) {
  auto rtn = AccumulatorType::kUndefined;
  const auto accum_loc = json_loc.getMember(JSONSchema_v1::Scales::kAccumulatorProp);
  if (accum_loc.isValid()) {
    auto item_type = RapidJSONUtils::getDataTypeFromJSONObj(accum_loc, true);

    RUNTIME_EX_ASSERT(
        item_type == QueryDataType::STRING,
        RapidJSONUtils::createJsonParseError(
            accum_loc,
            "Scale \"" + std::string(JSONSchema_v1::Scales::kAccumulatorProp) +
                "\" property must be a string."));

    auto accum_type_str = makeUpperCase(accum_loc.getString());

    if (accum_type_str == "MIN") {
      rtn = AccumulatorType::kMin;
    } else if (accum_type_str == "MAX") {
      rtn = AccumulatorType::kMax;
    } else if (accum_type_str == "BLEND") {
      rtn = AccumulatorType::kBlend;
    } else if (accum_type_str == "DENSITY") {
      rtn = AccumulatorType::kDensity;
    } else if (accum_type_str == "PCT") {
      rtn = AccumulatorType::kPct;
    } else {
      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
          accum_loc,
          "\"" + accum_loc.getString() +
              "\" is not a supported type for the scale property \"" +
              std::string(JSONSchema_v1::Scales::kAccumulatorProp) + "\"."));
    }
  }

  return rtn;
}

bool isScaleDomainCompatible(const ScaleType scaleType, const QueryDataType domainType) {
  // TODO(croot): put this in the scale classes? It's easier to do here because
  // otherwise we'd have to do template specializations, which would require a lot
  // of extra code, so keeping here for now.
  switch (scaleType) {
    case ScaleType::kLog:
    case ScaleType::kPow:
    case ScaleType::kSqrt:
      return (domainType == QueryDataType::DOUBLE || domainType == QueryDataType::FLOAT);
    case ScaleType::kQuantize:
    case ScaleType::kThreshold:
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
      return (inType == QueryDataType::UINT || inType == QueryDataType::INT);
    case QueryDataType::FLOAT:
      return (inType == QueryDataType::UINT || inType == QueryDataType::INT ||
              inType == QueryDataType::FLOAT);
    case QueryDataType::UINT64:
    case QueryDataType::INT64:
      return (inType == QueryDataType::UINT || inType == QueryDataType::INT ||
              inType == QueryDataType::UINT64 || inType == QueryDataType::INT64);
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
  } else if (srcTypeId == typeid(::GfxDriver::ColorRGBA)) {
    return QueryDataType::COLOR;
  } else if (srcTypeId == typeid(::GfxDriver::ColorHSL)) {
    return QueryDataType::COLOR;
  } else if (srcTypeId == typeid(::GfxDriver::ColorLAB)) {
    return QueryDataType::COLOR;
  } else if (srcTypeId == typeid(::GfxDriver::ColorHCL)) {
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
