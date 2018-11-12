#ifndef QUERYRENDERER_DATA_TYPES_H_
#define QUERYRENDERER_DATA_TYPES_H_

#include <GfxDriver/Colors/ColorHCL.h>
#include <GfxDriver/Colors/ColorHSL.h>
#include <GfxDriver/Colors/ColorLAB.h>
#include <GfxDriver/Colors/ColorRGBA.h>
#include <GfxDriver/Drivers/GL/Resources/GLBufferLayout.h>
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

bool isBaseDataTableType(const QueryDataTableType);
std::string getBaseDataTableTypesAsStr();

class BaseQueryDataTable;
typedef std::unique_ptr<BaseQueryDataTable> QueryDataTableUqPtr;
typedef std::shared_ptr<BaseQueryDataTable> QueryDataTableShPtr;

class BaseQueryDataTableJSON;
typedef std::unique_ptr<BaseQueryDataTableJSON> QueryDataTableJSONUqPtr;
typedef std::shared_ptr<BaseQueryDataTableJSON> QueryDataTableJSONShPtr;

class BaseQueryDataTableSQL;
typedef std::shared_ptr<BaseQueryDataTableSQL> QueryDataTableSqlShPtr;

class BaseQueryDataTableVBO;
typedef std::unique_ptr<BaseQueryDataTableVBO> QueryDataTableVBOUqPtr;
typedef std::shared_ptr<BaseQueryDataTableVBO> QueryDataTableVBOShPtr;

class BaseQueryPolyDataTable;
typedef std::unique_ptr<BaseQueryPolyDataTable> QueryPolyDataTableUqPtr;
typedef std::shared_ptr<BaseQueryPolyDataTable> QueryPolyDataTableShPtr;

class BaseQueryLineDataTable;
typedef std::unique_ptr<BaseQueryLineDataTable> QueryLineDataTableUqPtr;
typedef std::shared_ptr<BaseQueryLineDataTable> QueryLineDataTableShPtr;

class SqlQueryPolyDataTableJSON;
typedef std::shared_ptr<SqlQueryPolyDataTableJSON> SqlQueryPolyDataTableShPtr;

class SqlQueryLineDataTableJSON;
typedef std::shared_ptr<SqlQueryLineDataTableJSON> SqlQueryLineDataTableShPtr;

class SqlQueryPolyDataTableCache;
typedef std::shared_ptr<SqlQueryPolyDataTableCache> SqlQueryPolyDataTableCacheShPtr;

class QuerySourceDataTable;
typedef std::shared_ptr<QuerySourceDataTable> QuerySourceDataTableShPtr;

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
  static ::GfxDriver::GL::TypeGLShPtr getTypeGLPtr(const bool useInt64) {
    return std::make_shared<::GfxDriver::GL::TypeGL<BufferType, numComponents()>>(
        useInt64);
  }
};

template <typename T>
struct TypeToQueryDataTypeSelector<
    T,
    typename std::enable_if<::GfxDriver::Colors::is_color<T>::value ||
                            ::GfxDriver::Colors::is_color_union<T>::value>::type> {
  using BufferType = float;
  static constexpr int numComponents() { return 4; }
  static QueryDataType getQueryDataType() { return QueryDataType::COLOR; }
  static ::GfxDriver::GL::TypeGLShPtr getTypeGLPtr(const bool useInt64) {
    return std::make_shared<::GfxDriver::GL::TypeGL<BufferType, numComponents()>>(
        useInt64);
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
  static ::GfxDriver::GL::TypeGLShPtr getTypeGLPtr(const bool useInt64) {
    return std::make_shared<::GfxDriver::GL::TypeGL<BufferType, numComponents()>>(
        useInt64);
  }
};

bool isArithmeticQueryDataType(const QueryDataType type);
QueryDataType convertToQueryDataType(const ::GfxDriver::GL::GLBufferAttrType gltype);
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
  using type = GfxDriver::Colors::ColorUnion;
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
struct QueryDataTypeSelector<QueryDataType::POLYGON_DOUBLE> {
  using type = double;
};

}  // namespace QueryRenderer

std::ostream& operator<<(std::ostream& os, QueryRenderer::QueryDataType value);
std::ostream& operator<<(std::ostream& os, QueryRenderer::QueryDataTableType value);
std::ostream& operator<<(std::ostream& os, QueryRenderer::QueryDataTableBaseType value);

#endif  // QUERYRENDERER_DATA_TYPES_H_
