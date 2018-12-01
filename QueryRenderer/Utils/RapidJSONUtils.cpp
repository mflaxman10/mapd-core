#include "RapidJSONUtils.h"
#include "NumericUtils.h"
#include "StringUtils.h"
#include "rapidjson/stringbuffer.h"
#include "rapidjson/writer.h"

namespace QueryRenderer {

namespace {
template <typename FromType,
          typename ToType,
          typename std::enable_if<std::is_integral<FromType>::value>::type* = nullptr>
bool isLosslessIntegralConversion(const AnyDataType& dataType) {
  auto val = dataType.getVal<FromType>();
  return static_cast<FromType>(static_cast<ToType>(val)) == val;
}

template <
    typename FromType,
    typename ToType,
    typename std::enable_if<std::is_floating_point<FromType>::value>::type* = nullptr>
bool isLosslessFloatingPtConversion(const AnyDataType& dataType) {
  auto val = dataType.getVal<FromType>();
  auto convval = static_cast<FromType>(static_cast<ToType>(val)) == val;
  return convval <= val && convval >= val;
}

inline const char* getNullStr() {
  return "NULL";
}
}  // namespace

std::string RapidJSONUtils::getPointerPath(const rapidjson::Pointer& ptr) {
  rapidjson::StringBuffer sb;
  ptr.Stringify(sb);
  return sb.GetString();
}

std::string RapidJSONUtils::getObjAsString(const rapidjson::Value& obj) {
  rapidjson::StringBuffer sb;
  rapidjson::Writer<rapidjson::StringBuffer> writer(sb);
  obj.Accept(writer);
  return std::string(sb.GetString());
}

const std::string RapidJSONUtils::jsonErrorStrPrefix = "JSON parse error";
std::string RapidJSONUtils::getJsonParseErrorStr(const std::string& errStr) {
  return jsonErrorStrPrefix + ": " + errStr;
}

std::string RapidJSONUtils::getJsonParseErrorStr(const rapidjson::Value& obj,
                                                 const std::string& errStr) {
  return jsonErrorStrPrefix + " obj: " + getObjAsString(obj) + ": " + errStr;
}

std::string RapidJSONUtils::getJsonParseErrorStr(const RenderSession& render_session,
                                                 const std::string& errStr) {
  return jsonErrorStrPrefix + " " + std::string(render_session) + ": " + errStr;
}

std::string RapidJSONUtils::getJsonParseErrorStr(const RenderSession& render_session,
                                                 const rapidjson::Value& obj,
                                                 const std::string& errStr) {
  return jsonErrorStrPrefix + " " + std::string(render_session) +
         " obj: " + getObjAsString(obj) + ": " + errStr;
}

QueryDataType RapidJSONUtils::getDataTypeFromJSONObj(const rapidjson::Value& obj,
                                                     bool supportString) {
  return getAnyDataFromJSONObj(obj, supportString).getType();
}

AnyDataType RapidJSONUtils::getAnyDataFromJSONObj(const rapidjson::Value& obj,
                                                  bool supportString) {
  AnyDataType rtn;
  rapidjson::Type type = obj.GetType();
  int enumVal;

  switch (type) {
    case rapidjson::kNumberType:
      if (obj.IsInt()) {
        rtn.set(QueryDataType::INT, obj.GetInt());
      } else if (obj.IsUint()) {
        rtn.set(QueryDataType::UINT, obj.GetUint());
      } else if (obj.IsInt64()) {
        rtn.set(QueryDataType::INT64, obj.GetInt64());
      } else if (obj.IsUint64()) {
        rtn.set(QueryDataType::UINT64, obj.GetUint64());
      } else if (obj.IsDouble()) {
        double val = obj.GetDouble();

        // will be a float if it can be losslessly converted to a float
        // NOTE: version 1.1.0 and greater of rapidjson have functions
        // that do this check, IsLosslessFloat()
        double check = static_cast<double>(static_cast<float>(val));
        if (val >= check && val <= check) {
          rtn.set(QueryDataType::FLOAT, static_cast<float>(val));
        } else {
          rtn.set(QueryDataType::DOUBLE, val);
        }
      } else {
        THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
            obj, "RapidJSON number type is not supported."));
      }
      break;
    case rapidjson::kStringType: {
      // TODO(croot): pass valid string types to validate this or provide a validation
      // function as a pointer to validate the strings
      std::string val = obj.GetString();
      if (supportString) {
        rtn.set(QueryDataType::STRING, val);
      } else if (::GfxDriver::Colors::isColorString(val)) {
        rtn.set(QueryDataType::COLOR, ::GfxDriver::Colors::ColorUnion(val));
      } else if ((enumVal = convertStringToSymbolShapeEnum(val)) >= 0) {
        rtn.set(QueryDataType::SYMBOL_SHAPE_ENUM, enumVal);
      } else {
        THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
            obj, "non-color or non-symbol shape strings are not a supported type."));
      }
    } break;
    case rapidjson::kTrueType:
    case rapidjson::kFalseType:
      rtn.set(QueryDataType::BOOL, obj.GetBool());
      break;
    default:
      THROW_RUNTIME_EX(
          RapidJSONUtils::getJsonParseErrorStr(obj, "type from JSON is unsupported."));
  }

  return rtn;
}

QueryDataType RapidJSONUtils::getHigherPriorityDataType(
    const AnyDataType& baseDataType,
    const AnyDataType& checkDataType) {
  auto baseType = baseDataType.getType();
  auto checkType = checkDataType.getType();

  if (baseType == checkType) {
    return baseType;
  }

  switch (baseType) {
    case QueryDataType::FLOAT:
      if (checkType == QueryDataType::INT) {
        if (isLosslessIntegralConversion<int, float>(checkDataType)) {
          return QueryDataType::FLOAT;
        } else {
          // double will hold both
          return QueryDataType::DOUBLE;
        }
      } else if (checkType == QueryDataType::UINT) {
        if (isLosslessIntegralConversion<unsigned int, float>(checkDataType)) {
          return QueryDataType::FLOAT;
        } else {
          // double will hold both
          return QueryDataType::DOUBLE;
        }
      } else if (checkType == QueryDataType::INT64) {
        if (isLosslessIntegralConversion<int64_t, float>(checkDataType)) {
          return QueryDataType::FLOAT;
        }
      } else if (checkType == QueryDataType::UINT64) {
        if (isLosslessIntegralConversion<uint64_t, float>(checkDataType)) {
          return QueryDataType::FLOAT;
        }
      } else if (checkType == QueryDataType::DOUBLE) {
        return QueryDataType::DOUBLE;
      }
    // NOTE: intentionally not breaking the FLOAT case to let
    // INT64/UINT64 convertible to double pass thru
    case QueryDataType::DOUBLE:
      if (checkType == QueryDataType::UINT || checkType == QueryDataType::INT ||
          checkType == QueryDataType::FLOAT) {
        return QueryDataType::DOUBLE;
      } else if (checkType == QueryDataType::INT64) {
        if (isLosslessIntegralConversion<int64_t, double>(checkDataType)) {
          return QueryDataType::INT64;
        } else {
          return QueryDataType::DOUBLE;
        }
      } else if (checkType == QueryDataType::UINT64) {
        if (isLosslessIntegralConversion<uint64_t, double>(checkDataType)) {
          return QueryDataType::UINT64;
        } else {
          return QueryDataType::DOUBLE;
        }
      }
      break;
    case QueryDataType::INT:
      if (checkType == QueryDataType::UINT) {
        if (isLosslessIntegralConversion<int, unsigned int>(baseDataType)) {
          return QueryDataType::UINT;
        } else {
          // the int < 0, so int64 will hold both
          return QueryDataType::INT64;
        }
      } else if (checkType == QueryDataType::FLOAT) {
        if (isLosslessIntegralConversion<int, float>(baseDataType)) {
          return QueryDataType::FLOAT;
        } else {
          // double will hold both
          return QueryDataType::DOUBLE;
        }
      } else if (checkType == QueryDataType::UINT64) {
        if (isLosslessIntegralConversion<int, uint64_t>(baseDataType)) {
          return QueryDataType::UINT64;
        } else if (isLosslessIntegralConversion<uint64_t, double>(baseDataType)) {
          // double will hold both
          return QueryDataType::DOUBLE;
        }
      } else if (checkType == QueryDataType::INT64 ||
                 checkType == QueryDataType::DOUBLE) {
        return checkType;
      }
      break;
    case QueryDataType::UINT:
      if (checkType == QueryDataType::INT) {
        if (isLosslessIntegralConversion<int, unsigned int>(checkDataType)) {
          return QueryDataType::UINT;
        } else {
          // the int < 0, so int64 will hold both
          return QueryDataType::INT64;
        }
      } else if (checkType == QueryDataType::FLOAT) {
        if (isLosslessIntegralConversion<unsigned int, float>(baseDataType)) {
          return QueryDataType::FLOAT;
        } else {
          // double will hold both
          return QueryDataType::DOUBLE;
        }
      } else if (checkType == QueryDataType::INT64 ||
                 checkType == QueryDataType::UINT64 ||
                 checkType == QueryDataType::DOUBLE) {
        return checkType;
      }
      break;
    case QueryDataType::INT64:
      if (checkType == QueryDataType::INT || checkType == QueryDataType::UINT) {
        return QueryDataType::INT64;
      } else if (checkType == QueryDataType::FLOAT ||
                 checkType == QueryDataType::DOUBLE) {
        if (isLosslessIntegralConversion<int64_t, double>(baseDataType)) {
          // double will hold both
          return QueryDataType::DOUBLE;
        }
        return QueryDataType::INT64;
      } else if (checkType == QueryDataType::UINT64) {
        if (isLosslessIntegralConversion<int64_t, uint64_t>(baseDataType)) {
          return QueryDataType::UINT64;
        } else if (isLosslessIntegralConversion<int64_t, double>(baseDataType) &&
                   isLosslessIntegralConversion<uint64_t, double>(checkDataType)) {
          // double will hold both
          return QueryDataType::DOUBLE;
        }
        // let pass thru to throw an error
      }
      break;
    case QueryDataType::UINT64:
      if (checkType == QueryDataType::INT) {
        if (isLosslessIntegralConversion<int, uint64_t>(checkDataType)) {
          return QueryDataType::UINT64;
        } else if (isLosslessIntegralConversion<uint64_t, double>(baseDataType)) {
          // double will hold both
          return QueryDataType::DOUBLE;
        }
        // let pass thru to throw an error
      } else if (checkType == QueryDataType::UINT) {
        return QueryDataType::UINT64;
      } else if (checkType == QueryDataType::FLOAT ||
                 checkType == QueryDataType::DOUBLE) {
        if (isLosslessIntegralConversion<uint64_t, double>(baseDataType)) {
          // double will hold both
          return QueryDataType::DOUBLE;
        }
        if (checkDataType.getVal<double>() >= 0) {
          return QueryDataType::UINT64;
        }
        // let pass thru to throw an error
      } else if (checkType == QueryDataType::INT64) {
        if (isLosslessIntegralConversion<int64_t, uint64_t>(checkDataType)) {
          return QueryDataType::UINT64;
        } else if (isLosslessIntegralConversion<uint64_t, double>(baseDataType) &&
                   isLosslessIntegralConversion<int64_t, double>(checkDataType)) {
          // double will hold both
          return QueryDataType::DOUBLE;
        }
      }
      break;

    default:
      break;
  }

  THROW_RUNTIME_EX(std::string(baseDataType) + " is incompatible with " +
                   std::string(checkDataType));
  return baseType;
}

QueryDataType RapidJSONUtils::getHigherPriorityDataType(
    const QueryDataType baseDataType,
    const QueryDataType checkDataType) {
  if (baseDataType == checkDataType) {
    return baseDataType;
  }

  switch (baseDataType) {
    case QueryDataType::FLOAT:
      if (checkDataType == QueryDataType::INT || checkDataType == QueryDataType::UINT) {
        return QueryDataType::FLOAT;
      } else {
        return QueryDataType::DOUBLE;
      }
    case QueryDataType::DOUBLE:
      return QueryDataType::DOUBLE;
    case QueryDataType::INT:
      if (checkDataType == QueryDataType::UINT) {
        // if int < 0, so int64 will hold both
        return QueryDataType::INT64;
      } else if (checkDataType == QueryDataType::UINT64) {
        return QueryDataType::DOUBLE;
      } else if (checkDataType == QueryDataType::FLOAT ||
                 checkDataType == QueryDataType::INT64 ||
                 checkDataType == QueryDataType::DOUBLE) {
        return checkDataType;
      }
      break;
    case QueryDataType::UINT:
      if (checkDataType == QueryDataType::INT) {
        // if the int < 0, so int64 will hold both
        return QueryDataType::INT64;
      } else if (checkDataType == QueryDataType::FLOAT ||
                 checkDataType == QueryDataType::INT64 ||
                 checkDataType == QueryDataType::UINT64 ||
                 checkDataType == QueryDataType::DOUBLE) {
        return checkDataType;
      }
      break;
    case QueryDataType::INT64:
      if (checkDataType == QueryDataType::INT || checkDataType == QueryDataType::UINT) {
        return QueryDataType::INT64;
      } else if (checkDataType == QueryDataType::FLOAT ||
                 checkDataType == QueryDataType::DOUBLE) {
        return QueryDataType::DOUBLE;
      } else if (checkDataType == QueryDataType::UINT64) {
        return QueryDataType::DOUBLE;
      }
      break;
    case QueryDataType::UINT64:
      if (checkDataType == QueryDataType::INT) {
        return QueryDataType::DOUBLE;
      } else if (checkDataType == QueryDataType::UINT) {
        return QueryDataType::UINT64;
      } else if (checkDataType == QueryDataType::FLOAT ||
                 checkDataType == QueryDataType::DOUBLE) {
        return QueryDataType::DOUBLE;
      } else if (checkDataType == QueryDataType::INT64) {
        return QueryDataType::DOUBLE;
      }
      break;

    default:
      break;
  }

  THROW_RUNTIME_EX(to_string(baseDataType) + " is incompatible with " +
                   to_string(checkDataType));
  return baseDataType;
}

void RapidJSONUtils::writeValToJSON(rapidjson::Writer<rapidjson::StringBuffer>& writer,
                                    const bool val) {
  writer.Bool(val);
}

void RapidJSONUtils::writeValToJSON(rapidjson::Writer<rapidjson::StringBuffer>& writer,
                                    const std::string& val) {
  writer.String(val.c_str());
}

void RapidJSONUtils::writeValToJSON(rapidjson::Writer<rapidjson::StringBuffer>& writer,
                                    const int val) {
  if (val == getNullValue<int>()) {
    writer.String(getNullStr());
  } else {
    writer.Int(val);
  }
}

void RapidJSONUtils::writeValToJSON(rapidjson::Writer<rapidjson::StringBuffer>& writer,
                                    const unsigned val) {
  if (val == getNullValue<unsigned int>()) {
    writer.String(getNullStr());
  } else {
    writer.Uint(val);
  }
}

void RapidJSONUtils::writeValToJSON(rapidjson::Writer<rapidjson::StringBuffer>& writer,
                                    const int64_t val) {
  if (val == getNullValue<int64_t>()) {
    writer.String(getNullStr());
  } else {
    writer.Int64(val);
  }
}

void RapidJSONUtils::writeValToJSON(rapidjson::Writer<rapidjson::StringBuffer>& writer,
                                    const uint64_t val) {
  if (val == getNullValue<uint64_t>()) {
    writer.String(getNullStr());
  } else {
    writer.Uint64(val);
  }
}

void RapidJSONUtils::writeValToJSON(rapidjson::Writer<rapidjson::StringBuffer>& writer,
                                    const float val) {
  if (val == getNullValue<float>()) {
    writer.String(getNullStr());
  } else {
    writer.Double(val);
  }
}

void RapidJSONUtils::writeValToJSON(rapidjson::Writer<rapidjson::StringBuffer>& writer,
                                    const double val) {
  if (val == getNullValue<double>()) {
    writer.String(getNullStr());
  } else {
    writer.Double(val);
  }
}

void RapidJSONUtils::writeValToJSON(rapidjson::Writer<rapidjson::StringBuffer>& writer,
                                    const AnyDataType& val) {
  switch (val.getType()) {
    case QueryDataType::INT:
      writeValToJSON(writer, val.getVal<int>());
      break;
    case QueryDataType::UINT:
      writeValToJSON(writer, val.getVal<unsigned int>());
      break;
    case QueryDataType::FLOAT:
      writeValToJSON(writer, val.getVal<float>());
      break;
    case QueryDataType::INT64:
      writeValToJSON(writer, val.getVal<int64_t>());
      break;
    case QueryDataType::UINT64:
      writeValToJSON(writer, val.getVal<uint64_t>());
      break;
    case QueryDataType::DOUBLE:
      writeValToJSON(writer, val.getVal<double>());
      break;
    case QueryDataType::LINE_JOIN_ENUM: {
      auto enumVal = static_cast<LineJoinType>(val.getVal<int>());
      writer.String(makeLowerCase(to_string(enumVal)).c_str());
    } break;
    case QueryDataType::SYMBOL_SHAPE_ENUM: {
      auto enumVal = static_cast<SymbolShapeType>(val.getVal<int>());
      writer.String(makeLowerCase(to_string(enumVal)).c_str());
    } break;
    case QueryDataType::COLOR: {
      writer.String(
          std::string(val.getColorRef<::GfxDriver::Colors::ColorUnion>()).c_str());
    } break;
    case QueryDataType::STRING:
      writer.String(val.getStringVal().c_str());
      break;
    case QueryDataType::BOOL:
      writer.Bool(val.getVal<bool>());
      break;
    case QueryDataType::LINE_DOUBLE:
    case QueryDataType::POLYGON_DOUBLE:
      CHECK(false) << "Unsupported type " << to_string(val.getType());
  }
}

}  // namespace QueryRenderer
