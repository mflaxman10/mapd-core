#include "QueryRenderer/Data/Types.h"

#include "QueryRenderer/Utils/StringUtils.h"

namespace QueryRenderer {

using ::gfx::BufferAttrType;
using ::gfx::ColorHCL;
using ::gfx::ColorHSL;
using ::gfx::ColorLAB;
using ::gfx::ColorRGBA;
using ::gfx::ColorUnion;

std::string to_string(QueryDataType data_type) {
  switch (data_type) {
    case QueryDataType::UINT:
      return "UINT";
    case QueryDataType::INT:
      return "INT";
    case QueryDataType::FLOAT:
      return "FLOAT";
    case QueryDataType::DOUBLE:
      return "DOUBLE";
    case QueryDataType::UINT64:
      return "UINT64";
    case QueryDataType::INT64:
      return "INT64";
    case QueryDataType::COLOR:
      return "COLOR";
    case QueryDataType::STRING:
      return "STRING";
    case QueryDataType::BOOL:
      return "BOOL";
    case QueryDataType::LINE_JOIN_ENUM:
      return "LINE_JOIN_ENUM";
    case QueryDataType::SYMBOL_SHAPE_ENUM:
      return "SYMBOL_SHAPE_ENUM";
    case QueryDataType::ANGLE_UNIT_ENUM:
      return "ANGLE_UNIT_ENUM";
    case QueryDataType::POLYGON_DOUBLE:
      return "POLYGON_DOUBLE";
    case QueryDataType::LINE_DOUBLE:
      return "LINE_DOUBLE";
  }
  return "";
}

std::string to_string(QueryDataTableType data_table_type) {
  switch (data_table_type) {
    case QueryDataTableType::SQLQUERY:
      return "SQLQUERY";
    case QueryDataTableType::EMBEDDED:
      return "EMBEDDED";
    case QueryDataTableType::URL:
      return "URL";
    case QueryDataTableType::SOURCED:
      return "SOURCED";
    case QueryDataTableType::TRANSFORMED:
      return "TRANSFORMED";
    case QueryDataTableType::UNSUPPORTED:
      return "UNSUPPORTED";
  }
  return "";
}

std::string to_string(QueryDataTableBaseType data_table_base_type) {
  switch (data_table_base_type) {
    case QueryDataTableBaseType::BASIC_VBO:
      return "BASIC_VBO";
    case QueryDataTableBaseType::POLY:
      return "POLY";
    case QueryDataTableBaseType::LINE:
      return "LINE";
    case QueryDataTableBaseType::UNSUPPORTED:
      return "UNSUPPORTED";
  }
  return "";
}

bool isBaseDataTableType(const QueryDataTableType val) {
  switch (val) {
    case QueryDataTableType::SQLQUERY:
    case QueryDataTableType::EMBEDDED:
    case QueryDataTableType::URL:
      return true;
    case QueryDataTableType::SOURCED:
    case QueryDataTableType::TRANSFORMED:
    case QueryDataTableType::UNSUPPORTED:
      return false;
  }
  return false;
}

std::string getBaseDataTableTypesAsStr() {
  return enum_to_string<QueryDataTableType>(
      static_cast<QueryDataTableType>(0),
      QueryDataTableType::UNSUPPORTED,
      static_cast<std::string (*)(QueryDataTableType)>(&to_string),
      [](const QueryDataTableType val) { return isBaseDataTableType(val); });
}

template <>
QueryDataType TypeToQueryDataTypeSelector<uint32_t>::getQueryDataType() {
  return QueryDataType::UINT;
}

template <>
QueryDataType TypeToQueryDataTypeSelector<int32_t>::getQueryDataType() {
  return QueryDataType::INT;
}

template <>
QueryDataType TypeToQueryDataTypeSelector<float>::getQueryDataType() {
  return QueryDataType::FLOAT;
}

template <>
QueryDataType TypeToQueryDataTypeSelector<uint64_t>::getQueryDataType() {
  return QueryDataType::UINT64;
}

template <>
QueryDataType TypeToQueryDataTypeSelector<int64_t>::getQueryDataType() {
  return QueryDataType::INT64;
}

template <>
QueryDataType TypeToQueryDataTypeSelector<double>::getQueryDataType() {
  return QueryDataType::DOUBLE;
}

QueryDataType TypeToQueryDataTypeSelector<std::string>::getQueryDataType() {
  return QueryDataType::STRING;
}

bool isArithmeticQueryDataType(const QueryDataType type) {
  return type == QueryDataType::UINT || type == QueryDataType::INT ||
         type == QueryDataType::FLOAT || type == QueryDataType::DOUBLE ||
         type == QueryDataType::UINT64 || type == QueryDataType::INT64;
}

QueryDataType convertToQueryDataType(const gfx::BufferAttrType attr_type) {
  switch (attr_type) {
    case BufferAttrType::kUint:
      return QueryDataType::UINT;
    case BufferAttrType::kInt:
      return QueryDataType::INT;
    case BufferAttrType::kFloat:
      return QueryDataType::FLOAT;
    case BufferAttrType::kDouble:
      return QueryDataType::DOUBLE;
    case BufferAttrType::kVec4f:
      return QueryDataType::COLOR;
    case BufferAttrType::kUint64:
      return QueryDataType::UINT64;
    case BufferAttrType::kInt64:
      return QueryDataType::INT64;
    default:
      THROW_RUNTIME_EX(
          "GL buffer attribute type: " + std::to_string(static_cast<int>(attr_type)) +
          " cannot be converted into a query data type.");
  }

  return QueryDataType::INT;
}

QueryDataType convertToQueryDataType(const SQLTypeInfo& type_info) {
  if (type_info.is_string() && type_info.get_compression() == kENCODING_DICT) {
    return QueryDataType::STRING;
  }

  switch (type_info.get_type()) {
    case kBOOLEAN:
    case kTINYINT:
    case kSMALLINT:
    case kINT:
      return QueryDataType::INT;
    case kNUMERIC:
    case kDECIMAL:
    case kBIGINT:
      return QueryDataType::INT64;
    case kFLOAT:
      return QueryDataType::FLOAT;
    case kDOUBLE:
      return QueryDataType::DOUBLE;
    default:
      THROW_RUNTIME_EX("SQL type: " + type_info.get_type_name() +
                       " with compression: " + type_info.get_compression_name() +
                       " cannot be converted into a query data type.");
  }

  CHECK(false) << "SQL type: " << type_info.get_type_name()
               << ", compression: " << type_info.get_compression_name();
  return QueryDataType::INT;
}

std::ostream& operator<<(std::ostream& os, QueryDataType value) {
  os << to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, QueryDataTableType value) {
  os << to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, QueryDataTableBaseType value) {
  os << to_string(value);
  return os;
}

}  // namespace QueryRenderer
