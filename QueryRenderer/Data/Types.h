#ifndef QUERYRENDERER_DATA_TYPES_H_
#define QUERYRENDERER_DATA_TYPES_H_

#include <GfxDriver/Colors/ColorHCL.h>
#include <GfxDriver/Colors/ColorHSL.h>
#include <GfxDriver/Colors/ColorLAB.h>
#include <GfxDriver/Colors/ColorRGBA.h>
#include <GfxDriver/Drivers/GL/Resources/GLBufferLayout.h>
#include <QueryRenderer/Utils/EnumBitmaskOps.h>
#include <Shared/sqltypes.h>

#include <memory>

namespace QueryRenderer {

enum class QueryDataType {
  UINT = 0,
  INT,
  FLOAT,
  DOUBLE,
  UINT64,
  INT64,
  COLOR,
  STRING,
  BOOL,
  LINE_JOIN_ENUM,
  SYMBOL_SHAPE_ENUM,
  ANGLE_UNIT_ENUM,
  POLYGON_DOUBLE,
  LINE_DOUBLE
};

enum class QueryDataTableType {
  SQLQUERY = 0,
  EMBEDDED,
  URL,
  SOURCED,
  TRANSFORMED,
  UNSUPPORTED  // leave UNSUPPORTED as last enum
};

enum class QueryDataTableBaseType {
  BASIC_VBO = 0,
  POLY,
  LINE,
  UNSUPPORTED  // leave as last enum
};

// Layout changed flags for query data table.
enum class QDTLayoutChangedFlags : uint8_t {
  kNone = 0x00,
  kVboContents = 0x01,          // vbo contents
  kVboOffset = 0x02,            // vbo layout offset
  kVboContentsOrOffset = 0x03,  // vbo contents or offset
  kSsboContents = 0x04          // ssbo contents
};

ENABLE_BITMASK_OPS(QDTLayoutChangedFlags);

bool isBaseDataTableType(const QueryDataTableType);
std::string getBaseDataTableTypesAsStr();

class BaseQueryDataTable;
using QueryDataTableUqPtr = std::unique_ptr<BaseQueryDataTable>;
using QueryDataTableShPtr = std::shared_ptr<BaseQueryDataTable>;

class BaseQueryDataTableJSON;
using QueryDataTableJSONUqPtr = std::unique_ptr<BaseQueryDataTableJSON>;
using QueryDataTableJSONShPtr = std::shared_ptr<BaseQueryDataTableJSON>;

class BaseQueryDataTableSQL;
using QueryDataTableSqlShPtr = std::shared_ptr<BaseQueryDataTableSQL>;

class BaseQueryDataTableVBO;
using QueryDataTableVBOUqPtr = std::unique_ptr<BaseQueryDataTableVBO>;
using QueryDataTableVBOShPtr = std::shared_ptr<BaseQueryDataTableVBO>;

class BaseQueryPolyDataTable;
using QueryPolyDataTableUqPtr = std::unique_ptr<BaseQueryPolyDataTable>;
using QueryPolyDataTableShPtr = std::shared_ptr<BaseQueryPolyDataTable>;

class BaseQueryLineDataTable;
using QueryLineDataTableUqPtr = std::unique_ptr<BaseQueryLineDataTable>;
using QueryLineDataTableShPtr = std::shared_ptr<BaseQueryLineDataTable>;

class SqlQueryPolyDataTableJSON;
using SqlQueryPolyDataTableShPtr = std::shared_ptr<SqlQueryPolyDataTableJSON>;

class SqlQueryLineDataTableJSON;
using SqlQueryLineDataTableShPtr = std::shared_ptr<SqlQueryLineDataTableJSON>;

class SqlQueryPolyDataTableCache;
using SqlQueryPolyDataTableCacheShPtr = std::shared_ptr<SqlQueryPolyDataTableCache>;

class QuerySourceDataTable;
using QuerySourceDataTableShPtr = std::shared_ptr<QuerySourceDataTable>;

std::string to_string(QueryDataType dataType);
std::string to_string(QueryDataTableType dataTableType);
std::string to_string(QueryDataTableBaseType dataTableBaseType);

template <typename T, class Enable = void>
struct TypeToQueryDataTypeSelector {
  using BufferType = T;
  static constexpr int numComponents() { return 1; }
  static QueryDataType getQueryDataType() {
    CHECK(false) << "Needs to be defined in a specialization";
    return QueryDataType::INT;
  }
  static ::GfxDriver::GL::TypeGLShPtr getTypeGLPtr() {
    return std::make_shared<::GfxDriver::GL::TypeGL<BufferType, numComponents()>>();
  }
};

template <typename T>
struct TypeToQueryDataTypeSelector<
    T,
    typename std::enable_if<::GfxDriver::is_color<T>::value ||
                            ::GfxDriver::is_color_union<T>::value>::type> {
  using BufferType = float;
  static constexpr int numComponents() { return 4; }
  static QueryDataType getQueryDataType() { return QueryDataType::COLOR; }
  static ::GfxDriver::GL::TypeGLShPtr getTypeGLPtr() {
    return std::make_shared<::GfxDriver::GL::TypeGL<BufferType, numComponents()>>();
  }
};

template <>
QueryDataType TypeToQueryDataTypeSelector<uint32_t>::getQueryDataType();

template <>
QueryDataType TypeToQueryDataTypeSelector<int32_t>::getQueryDataType();

template <>
QueryDataType TypeToQueryDataTypeSelector<float>::getQueryDataType();

template <>
QueryDataType TypeToQueryDataTypeSelector<uint64_t>::getQueryDataType();

template <>
QueryDataType TypeToQueryDataTypeSelector<int64_t>::getQueryDataType();

template <>
QueryDataType TypeToQueryDataTypeSelector<double>::getQueryDataType();

template <>
struct TypeToQueryDataTypeSelector<std::string> {
  using BufferType = int32_t;
  static constexpr int numComponents() { return 1; }
  static QueryDataType getQueryDataType();
  static ::GfxDriver::GL::TypeGLShPtr getTypeGLPtr() {
    return std::make_shared<::GfxDriver::GL::TypeGL<BufferType, numComponents()>>();
  }
};

bool isArithmeticQueryDataType(const QueryDataType type);
QueryDataType convertToQueryDataType(const ::GfxDriver::BufferAttrType gltype);
QueryDataType convertToQueryDataType(const SQLTypeInfo& typeinfo);

template <QueryDataType dataType>
struct QueryDataTypeSelector {
  using type = void;
};
template <>
struct QueryDataTypeSelector<QueryDataType::UINT> {
  using type = uint32_t;
};
template <>
struct QueryDataTypeSelector<QueryDataType::INT> {
  using type = int32_t;
};
template <>
struct QueryDataTypeSelector<QueryDataType::FLOAT> {
  using type = float;
};
template <>
struct QueryDataTypeSelector<QueryDataType::DOUBLE> {
  using type = double;
};
template <>
struct QueryDataTypeSelector<QueryDataType::UINT64> {
  using type = uint64_t;
};
template <>
struct QueryDataTypeSelector<QueryDataType::INT64> {
  using type = int64_t;
};
template <>
struct QueryDataTypeSelector<QueryDataType::COLOR> {
  using type = GfxDriver::ColorUnion;
};
template <>
struct QueryDataTypeSelector<QueryDataType::STRING> {
  using type = std::string;
};
template <>
struct QueryDataTypeSelector<QueryDataType::BOOL> {
  using type = bool;
};
template <>
struct QueryDataTypeSelector<QueryDataType::LINE_JOIN_ENUM> {
  using type = unsigned int;
};
template <>
struct QueryDataTypeSelector<QueryDataType::SYMBOL_SHAPE_ENUM> {
  using type = unsigned int;
};
template <>
struct QueryDataTypeSelector<QueryDataType::ANGLE_UNIT_ENUM> {
  using type = unsigned int;
};
template <>
struct QueryDataTypeSelector<QueryDataType::POLYGON_DOUBLE> {
  using type = double;
};

std::ostream& operator<<(std::ostream&, QueryDataType);
std::ostream& operator<<(std::ostream&, QueryDataTableType);
std::ostream& operator<<(std::ostream&, QueryDataTableBaseType);

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_DATA_TYPES_H_
