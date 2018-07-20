#ifndef QUERYRENDERER_DATA_TYPES_H_
#define QUERYRENDERER_DATA_TYPES_H_

#include <Rendering/Colors/ColorHCL.h>
#include <Rendering/Colors/ColorHSL.h>
#include <Rendering/Colors/ColorLAB.h>
#include <Rendering/Colors/ColorRGBA.h>
#include <Rendering/Renderer/GL/Resources/GLBufferLayout.h>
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

template <typename T>
struct TypeToQueryDataTypeSelector {};

template <>
struct TypeToQueryDataTypeSelector<unsigned int> {
  static QueryDataType getQueryDataType();
  static ::Rendering::GL::TypeGLShPtr getTypeGLPtr(
      const std::set<std::string>& supportedExtensions);
};

template <>
struct TypeToQueryDataTypeSelector<int> {
  static QueryDataType getQueryDataType();
  static ::Rendering::GL::TypeGLShPtr getTypeGLPtr(
      const std::set<std::string>& supportedExtensions);
};

template <>
struct TypeToQueryDataTypeSelector<float> {
  static QueryDataType getQueryDataType();
  static ::Rendering::GL::TypeGLShPtr getTypeGLPtr(
      const std::set<std::string>& supportedExtensions);
};

template <>
struct TypeToQueryDataTypeSelector<uint64_t> {
  static QueryDataType getQueryDataType();
  static ::Rendering::GL::TypeGLShPtr getTypeGLPtr(
      const std::set<std::string>& supportedExtensions);
};

template <>
struct TypeToQueryDataTypeSelector<int64_t> {
  static QueryDataType getQueryDataType();
  static ::Rendering::GL::TypeGLShPtr getTypeGLPtr(
      const std::set<std::string>& supportedExtensions);
};

template <>
struct TypeToQueryDataTypeSelector<double> {
  static QueryDataType getQueryDataType();
  static ::Rendering::GL::TypeGLShPtr getTypeGLPtr(
      const std::set<std::string>& supportedExtensions);
};

template <>
struct TypeToQueryDataTypeSelector<Rendering::Colors::ColorRGBA> {
  static QueryDataType getQueryDataType();
  static ::Rendering::GL::TypeGLShPtr getTypeGLPtr(
      const std::set<std::string>& supportedExtensions);
};

template <>
struct TypeToQueryDataTypeSelector<Rendering::Colors::ColorHSL> {
  static QueryDataType getQueryDataType();
  static ::Rendering::GL::TypeGLShPtr getTypeGLPtr(
      const std::set<std::string>& supportedExtensions);
};

template <>
struct TypeToQueryDataTypeSelector<Rendering::Colors::ColorLAB> {
  static QueryDataType getQueryDataType();
  static ::Rendering::GL::TypeGLShPtr getTypeGLPtr(
      const std::set<std::string>& supportedExtensions);
};

template <>
struct TypeToQueryDataTypeSelector<Rendering::Colors::ColorHCL> {
  static QueryDataType getQueryDataType();
  static ::Rendering::GL::TypeGLShPtr getTypeGLPtr(
      const std::set<std::string>& supportedExtensions);
};

template <>
struct TypeToQueryDataTypeSelector<Rendering::Colors::ColorUnion> {
  static QueryDataType getQueryDataType();
  static ::Rendering::GL::TypeGLShPtr getTypeGLPtr(
      const std::set<std::string>& supportedExtensions);
};

template <>
struct TypeToQueryDataTypeSelector<std::string> {
  static QueryDataType getQueryDataType();
  static ::Rendering::GL::TypeGLShPtr getTypeGLPtr(
      const std::set<std::string>& supportedExtensions);
};

bool isArithmeticQueryDataType(const QueryDataType type);
QueryDataType convertToQueryDataType(
    const ::Rendering::GL::Resources::GLBufferAttrType gltype);
QueryDataType convertToQueryDataType(const SQLTypeInfo& typeinfo);

template <QueryDataType dataType>
struct QueryDataTypeSelector {
  using type = void;
};
template <>
struct QueryDataTypeSelector<QueryDataType::UINT> {
  using type = unsigned int;
};
template <>
struct QueryDataTypeSelector<QueryDataType::INT> {
  using type = int;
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
  using type = Rendering::Colors::ColorUnion;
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
