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

std::string to_string(const JSONValueType type) {
  using vt = JSONValueType;
  switch (type) {
    case vt::kBool:
      return "bool";
    case vt::kNumber:
      return "number";
    case vt::kUInt:
      return "unsigned integer";
    case vt::kInt:
      return "integer";
    case vt::kUInt64:
      return "unsigned 64-bit integer";
    case vt::kInt64:
      return "64-bit integer";
    case vt::kDouble:
      return "double";
    case vt::kString:
      return "string";
    case vt::kObject:
      return "object";
    case vt::kArray:
      return "array";
  }
  return std::string();
}

}  // namespace

JSONLocation JSONLocation::operator[](const size_t i) const {
  CHECK(value) << RapidJSONUtils::getPointerPath(path);
  return JSONLocation(getRenderSessionRef(), &(*value)[i], path.Append(i));
}

JSONLocation JSONLocation::operator[](const std::string& key) const {
  CHECK(value) << RapidJSONUtils::getPointerPath(path);
  return JSONLocation(getRenderSessionRef(),
                      &(*value)[key.c_str()],
                      path.Append(key.c_str(), key.length()));
}

bool JSONLocation::hasMember(const std::string& key) const {
  if (value) {
    return value->HasMember(key.c_str());
  }
  return false;
}

JSONLocation JSONLocation::getMember(const std::string& key) const {
  JSONLocation rtn{
      getRenderSessionRef(), nullptr, path.Append(key.c_str(), key.length())};
  const auto mitr = value->FindMember(key.c_str());
  if (mitr != value->MemberEnd()) {
    rtn.value = &mitr->value;
  }
  return rtn;
}

JSONLocation JSONLocation::getMember(const std::string& key,
                                     const JSONValueType expectsType,
                                     const bool isRequired) const {
  if (hasMember(key)) {
    auto loc = getMember(key);
    RUNTIME_EX_ASSERT(loc.isType(expectsType),
                      RapidJSONUtils::createJsonParseError(
                          loc,
                          "the \"" + key + "\" member must be of type " +
                              to_string(expectsType) + "."));
    return loc;
  } else {
    RUNTIME_EX_ASSERT(!isRequired,
                      RapidJSONUtils::createJsonParseError(
                          *this, "\"" + key + "\" property is required."));
    return JSONLocation();
  }
}

JSONLocation JSONLocation::getArrayMember(const size_t i,
                                          const JSONValueType expectsType) const {
  CHECK(isArray());
  CHECK_LT(i, size());
  auto rtn = (*this)[i];
  RUNTIME_EX_ASSERT(
      rtn.isType(expectsType),
      RapidJSONUtils::createJsonParseError(
          *this, "array member must be of type " + to_string(expectsType) + "."));
  return rtn;
}

std::vector<std::string> JSONLocation::getMemberNames() const {
  std::vector<std::string> rtn(value ? value->MemberCount() : 0);
  if (value) {
    size_t i = 0;
    for (auto itr = value->MemberBegin(); itr != value->MemberEnd(); ++itr, ++i) {
      rtn[i] = itr->name.GetString();
    }
  }
  return rtn;
}

std::string RapidJSONUtils::getObjAsString(const rapidjson::Value& obj) {
  rapidjson::StringBuffer sb;
  rapidjson::Writer<rapidjson::StringBuffer> writer(sb);
  obj.Accept(writer);
  return std::string(sb.GetString());
}

JSONRefErrorLogger RapidJSONUtils::createJsonParseError(const JSONLocation& objLoc,
                                                        std::string&& errStr) {
  return JSONRefErrorLogger(
      objLoc.getRenderSessionRef(), objLoc.getPathRef(), std::move(errStr));
}

JSONRefErrorLogger RapidJSONUtils::createJsonParseError(
    const RenderSession& renderSession,
    const rapidjson::Pointer& objPath,
    std::string&& errStr) {
  return JSONRefErrorLogger(renderSession, objPath, std::move(errStr));
}

QueryDataType RapidJSONUtils::getDataTypeFromJSONObj(const JSONLocation& objLoc,
                                                     bool supportString) {
  return getAnyDataFromJSONObj(objLoc, supportString).getType();
}

AnyDataType RapidJSONUtils::getAnyDataFromJSONObj(const JSONLocation& objLoc,
                                                  bool supportString) {
  AnyDataType rtn;
  const auto& obj = objLoc.getValueRef();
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
        THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
            objLoc, "RapidJSON number type is not supported."));
      }
      break;
    case rapidjson::kStringType: {
      // TODO(croot): pass valid string types to validate this or provide a validation
      // function as a pointer to validate the strings
      std::string val = obj.GetString();
      if (supportString) {
        rtn.set(QueryDataType::STRING, val);
      } else if (::GfxDriver::isColorString(val)) {
        rtn.set(QueryDataType::COLOR, ::GfxDriver::ColorUnion(val));
      } else if ((enumVal = convertStringToSymbolShapeEnum(val)) >= 0) {
        rtn.set(QueryDataType::SYMBOL_SHAPE_ENUM, enumVal);
      } else if ((enumVal = convertStringToSymbolAngleUnitEnum(val)) >= 0) {
        rtn.set(QueryDataType::ANGLE_UNIT_ENUM, enumVal);
      } else {
        THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
            objLoc, "non-color or non-symbol shape strings are not a supported type."));
      }
      break;
    }
    case rapidjson::kTrueType:
    case rapidjson::kFalseType:
      rtn.set(QueryDataType::BOOL, obj.GetBool());
      break;
    default:
      THROW_RUNTIME_EX(
          RapidJSONUtils::createJsonParseError(objLoc, "type from JSON is unsupported."));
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

rapidjson::Value RapidJSONUtils::valToJSON(
    const std::string& val,
    rapidjson::Document::AllocatorType& allocator) {
  return rapidjson::Value(val.c_str(), val.length(), allocator);
}

rapidjson::Value RapidJSONUtils::valToJSON(
    const AnyDataType& val,
    rapidjson::Document::AllocatorType& allocator) {
  switch (val.getType()) {
    case QueryDataType::INT:
      return valToJSON(val.getVal<int>(), allocator);
    case QueryDataType::UINT:
      return valToJSON(val.getVal<unsigned int>(), allocator);
    case QueryDataType::FLOAT:
      return valToJSON(val.getVal<float>(), allocator);
    case QueryDataType::INT64:
      return valToJSON(val.getVal<int64_t>(), allocator);
    case QueryDataType::UINT64:
      return valToJSON(val.getVal<uint64_t>(), allocator);
    case QueryDataType::DOUBLE:
      return valToJSON(val.getVal<double>(), allocator);
    case QueryDataType::LINE_JOIN_ENUM:
      return valToJSON(
          makeLowerCase(to_string(static_cast<LineJoinType>(val.getVal<int>()))),
          allocator);
    case QueryDataType::SYMBOL_SHAPE_ENUM:
      return valToJSON(
          makeLowerCase(to_string(static_cast<SymbolShapeType>(val.getVal<int>()))),
          allocator);
    case QueryDataType::ANGLE_UNIT_ENUM:
      return valToJSON(
          makeLowerCase(to_string(static_cast<AngleUnit>(val.getVal<int>()))), allocator);
    case QueryDataType::COLOR:
      return valToJSON(val.getColorRef<::GfxDriver::ColorUnion>(), allocator);
    case QueryDataType::STRING:
      return valToJSON(val.getStringVal(), allocator);
    case QueryDataType::BOOL:
      return valToJSON(val.getVal<bool>(), allocator);
    case QueryDataType::LINE_DOUBLE:
    case QueryDataType::POLYGON_DOUBLE:
      CHECK(false) << "Unsupported type " << to_string(val.getType());
  }
  return rapidjson::Value();
}
}  // namespace QueryRenderer
