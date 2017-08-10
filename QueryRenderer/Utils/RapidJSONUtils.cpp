#include "RapidJSONUtils.h"
#include "rapidjson/stringbuffer.h"
#include "rapidjson/writer.h"

#include <Rendering/Colors/Utils.h>
#include <Rendering/Colors/ColorUnion.h>

namespace QueryRenderer {

template <typename FromType,
          typename ToType,
          typename std::enable_if<std::is_integral<FromType>::value>::type* = nullptr>
bool isLosslessIntegralConversion(const AnyDataType& dataType) {
  auto val = dataType.getVal<FromType>();
  return static_cast<FromType>(static_cast<ToType>(val)) == val;
}

template <typename FromType,
          typename ToType,
          typename std::enable_if<std::is_floating_point<FromType>::value>::type* = nullptr>
bool isLosslessFloatingPtConversion(const AnyDataType& dataType) {
  auto val = dataType.getVal<FromType>();
  auto convval = static_cast<FromType>(static_cast<ToType>(val)) == val;
  return convval <= val && convval >= val;
}

void AnyDataType::set(const QueryDataType type, const boost::any& val) {
  _type = type;
  _val = val;
}

void AnyDataType::convertToType(const QueryDataType newType) {
  if (newType == _type) {
    return;
  }

  RUNTIME_EX_ASSERT(isArithmeticQueryDataType(newType),
                    "Cannot convert from data type: " + to_string(_type) + " to data type: " + to_string(_type) +
                        ". Can only convert between numeric types.");

  switch (newType) {
    case QueryDataType::UINT:
      convertToType<unsigned int>();
      break;
    case QueryDataType::INT:
      convertToType<int>();
      break;
    case QueryDataType::FLOAT:
      convertToType<float>();
      break;
    case QueryDataType::DOUBLE:
      convertToType<double>();
      break;
    case QueryDataType::UINT64:
      convertToType<uint64_t>();
      break;
    case QueryDataType::INT64:
      convertToType<int64_t>();
      break;
    default:
      CHECK(false) << "Should not have reached this point" << std::endl;
      break;
  }
}

std::string AnyDataType::getStringVal() const {
  // TODO(croot): support converting any type to a string
  RUNTIME_EX_ASSERT(_type == QueryDataType::STRING,
                    "Cannot extract a string from the AnyDataType object. It is marked as a " + to_string(_type) + ".");
  if (_val.empty()) {
    return "";
  }

  try {
    return boost::any_cast<std::string>(_val);
  } catch (boost::bad_any_cast& err) {
    THROW_RUNTIME_EX(
        "Cannot get a string value of the AnyDataType. Its internals have gotten out of sync. It's labeled as a " +
        to_string(_type) + " but its value is not.");
  }
}

bool AnyDataType::operator==(const AnyDataType& other) const {
  if (_type != other._type || _val.type() != other._val.type()) {
    return false;
  } else if (_val.empty()) {
    // both are empty, so they're equal
    return true;
  }

  try {
    switch (_type) {
      case QueryDataType::INT:
        return boost::any_cast<int>(_val) == boost::any_cast<int>(other._val);
      case QueryDataType::UINT:
        return boost::any_cast<unsigned int>(_val) == boost::any_cast<unsigned int>(other._val);
      case QueryDataType::FLOAT:
        return boost::any_cast<float>(_val) == boost::any_cast<float>(other._val);
      case QueryDataType::INT64:
        return boost::any_cast<int64_t>(_val) == boost::any_cast<int64_t>(other._val);
      case QueryDataType::UINT64:
        return boost::any_cast<uint64_t>(_val) == boost::any_cast<uint64_t>(other._val);
      case QueryDataType::DOUBLE:
        return boost::any_cast<double>(_val) == boost::any_cast<double>(other._val);
      case QueryDataType::LINE_JOIN_ENUM:
      case QueryDataType::SYMBOL_SHAPE_ENUM:
        return boost::any_cast<int>(_val) == boost::any_cast<int>(other._val);
      case QueryDataType::COLOR:
        return getColorRef<::Rendering::Colors::ColorUnion>() == other.getColorRef<::Rendering::Colors::ColorUnion>();
      case QueryDataType::STRING:
        return getStringVal() == other.getStringVal();
      case QueryDataType::BOOL:
        return boost::any_cast<bool>(_val) == boost::any_cast<bool>(other._val);
      case QueryDataType::POLYGON_DOUBLE:
        CHECK(false);
      case QueryDataType::LINE_DOUBLE:
        CHECK(false);
    }
  } catch (boost::bad_any_cast& err) {
    THROW_RUNTIME_EX(
        "Cannot compare AnyDataTypes. The internals of one of the objects have gotten out of sync. The object left "
        "of the operand is labeled as a " +
        to_string(_type) + " and its value is a " + _val.type().name() +
        ". The object to the right of the operand is labeled as a " + to_string(other._type) + " and its value is a " +
        other._val.type().name() + ".");
  }

  return false;
}

AnyDataType::operator std::string() const {
  std::string rtn = "type: " + to_string(_type) + " val: ";
  if (_val.empty()) {
    rtn += "empty";
  }

  try {
    switch (_type) {
      case QueryDataType::INT:
        rtn += std::to_string(boost::any_cast<int>(_val));
        return rtn;
      case QueryDataType::UINT:
        rtn += std::to_string(boost::any_cast<unsigned int>(_val));
        return rtn;
      case QueryDataType::FLOAT:
        rtn += std::to_string(boost::any_cast<float>(_val));
        return rtn;
      case QueryDataType::INT64:
        rtn += std::to_string(boost::any_cast<int64_t>(_val));
        return rtn;
      case QueryDataType::UINT64:
        rtn += std::to_string(boost::any_cast<uint64_t>(_val));
        return rtn;
      case QueryDataType::DOUBLE:
        rtn += std::to_string(boost::any_cast<double>(_val));
        return rtn;
      case QueryDataType::COLOR:
        rtn += std::string(boost::any_cast<::Rendering::Colors::ColorUnion>(_val));
        return rtn;
      case QueryDataType::STRING:
        rtn += std::string(boost::any_cast<std::string>(_val));
        return rtn;
      case QueryDataType::BOOL:
        rtn += std::to_string(boost::any_cast<bool>(_val));
        return rtn;
      case QueryDataType::LINE_JOIN_ENUM:
        rtn += to_string(static_cast<LineJoinType>(boost::any_cast<int>(_val)));
        return rtn;
      case QueryDataType::SYMBOL_SHAPE_ENUM:
        rtn += to_string(static_cast<SymbolShapeType>(boost::any_cast<int>(_val)));
        return rtn;
      case QueryDataType::POLYGON_DOUBLE:
        break;
      case QueryDataType::LINE_DOUBLE:
        break;
    }
  } catch (boost::bad_any_cast& err) {
    THROW_RUNTIME_EX(
        "Cannot convert AnyDataType to a string. Its internals have gotten out of sync. It's labeled as a " +
        to_string(_type) + " but its value is not.");
  }

  THROW_RUNTIME_EX("Conversion of AnyDataType type " + to_string(_type) + " to a string is not yet supported");
  return rtn;
}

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

std::string RapidJSONUtils::getJsonParseErrorStr(const rapidjson::Value& obj, const std::string& errStr) {
  return jsonErrorStrPrefix + " obj: " + getObjAsString(obj) + ": " + errStr;
}

std::string RapidJSONUtils::getJsonParseErrorStr(const UserWidgetIdPair& userWidget, const std::string& errStr) {
  return jsonErrorStrPrefix + " " + to_string(userWidget) + ": " + errStr;
}

std::string RapidJSONUtils::getJsonParseErrorStr(const UserWidgetIdPair& userWidget,
                                                 const rapidjson::Value& obj,
                                                 const std::string& errStr) {
  return jsonErrorStrPrefix + " " + to_string(userWidget) + " obj: " + getObjAsString(obj) + ": " + errStr;
}

QueryDataType RapidJSONUtils::getDataTypeFromJSONObj(const rapidjson::Value& obj, bool supportString) {
  return getAnyDataFromJSONObj(obj, supportString).getType();
}

AnyDataType RapidJSONUtils::getAnyDataFromJSONObj(const rapidjson::Value& obj, bool supportString) {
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
        THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(obj, "RapidJSON number type is not supported."));
      }
      break;
    case rapidjson::kStringType: {
      // TODO(croot): pass valid string types to validate this or provide a validation
      // function as a pointer to validate the strings
      std::string val = obj.GetString();
      if (supportString) {
        rtn.set(QueryDataType::STRING, val);
      } else if (::Rendering::Colors::isColorString(val)) {
        rtn.set(QueryDataType::COLOR, ::Rendering::Colors::ColorUnion(val));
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
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(obj, "type from JSON is unsupported."));
  }

  return rtn;
}

QueryDataType RapidJSONUtils::getHigherPriorityDataType(const AnyDataType& baseDataType,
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
      if (checkType == QueryDataType::UINT || checkType == QueryDataType::INT || checkType == QueryDataType::FLOAT) {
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
      } else if (checkType == QueryDataType::INT64 || checkType == QueryDataType::DOUBLE) {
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
      } else if (checkType == QueryDataType::INT64 || checkType == QueryDataType::UINT64 ||
                 checkType == QueryDataType::DOUBLE) {
        return checkType;
      }
      break;
    case QueryDataType::INT64:
      if (checkType == QueryDataType::INT || checkType == QueryDataType::UINT) {
        return QueryDataType::INT64;
      } else if (checkType == QueryDataType::FLOAT || checkType == QueryDataType::DOUBLE) {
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
      } else if (checkType == QueryDataType::FLOAT || checkType == QueryDataType::DOUBLE) {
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

  THROW_RUNTIME_EX(std::string(baseDataType) + " is incompatible with " + std::string(checkDataType));
  return baseType;
}

}  // namespace QueryRenderer
