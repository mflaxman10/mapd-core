#include "Types.h"
#include "../Utils/StringUtils.h"

namespace QueryRenderer {

using ::GfxDriver::Colors::ColorHCL;
using ::GfxDriver::Colors::ColorHSL;
using ::GfxDriver::Colors::ColorLAB;
using ::GfxDriver::Colors::ColorRGBA;
using ::GfxDriver::Colors::ColorUnion;
using ::GfxDriver::GL::GLBufferAttrType;

std::string to_string(QueryDataType dataType) {
  switch (dataType) {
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
    case QueryDataType::POLYGON_DOUBLE:
      return "POLYGON_DOUBLE";
    case QueryDataType::LINE_DOUBLE:
      return "LINE_DOUBLE";
  }
  return "";
}

std::string to_string(QueryDataTableType dataTableType) {
  switch (dataTableType) {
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

std::string to_string(QueryDataTableBaseType dataTableBaseType) {
  switch (dataTableBaseType) {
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

QueryDataType convertToQueryDataType(const ::GfxDriver::GL::GLBufferAttrType attrType) {
  switch (attrType) {
    case GLBufferAttrType::UINT:
      return QueryDataType::UINT;
    case GLBufferAttrType::INT:
      return QueryDataType::INT;
    case GLBufferAttrType::FLOAT:
      return QueryDataType::FLOAT;
    case GLBufferAttrType::DOUBLE:
      return QueryDataType::DOUBLE;
    case GLBufferAttrType::VEC4F:
      return QueryDataType::COLOR;
    case GLBufferAttrType::UINT64:
      return QueryDataType::UINT64;
    case GLBufferAttrType::INT64:
      return QueryDataType::INT64;
    default:
      THROW_RUNTIME_EX(
          "GL buffer attribute type: " + std::to_string(static_cast<int>(attrType)) +
          " cannot be converted into a query data type.");
  }

  return QueryDataType::INT;
}

QueryDataType convertToQueryDataType(const SQLTypeInfo& typeinfo) {
  if (typeinfo.is_string() && typeinfo.get_compression() == kENCODING_DICT) {
    return QueryDataType::STRING;
  }

  switch (typeinfo.get_type()) {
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
    case kBOOLEAN:
      return QueryDataType::BOOL;
    default:
      THROW_RUNTIME_EX("SQL type: " + typeinfo.get_type_name() +
                       " with compression: " + typeinfo.get_compression_name() +
                       " cannot be converted into a query data type.");
  }

  CHECK(false) << "SQL type: " << typeinfo.get_type_name()
               << ", compression: " << typeinfo.get_compression_name();
  return QueryDataType::INT;
}

}  // namespace QueryRenderer

std::ostream& operator<<(std::ostream& os, QueryRenderer::QueryDataType value) {
  os << QueryRenderer::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, QueryRenderer::QueryDataTableType value) {
  os << QueryRenderer::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, QueryRenderer::QueryDataTableBaseType value) {
  os << QueryRenderer::to_string(value);
  return os;
}
