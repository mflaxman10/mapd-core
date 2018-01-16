#ifndef QUERYRENDERER_DATA_BASEQUERYDATATABLE_H_
#define QUERYRENDERER_DATA_BASEQUERYDATATABLE_H_

#include "Types.h"
#include "../Types.h"
#include "../Interop/Types.h"

#include "rapidjson/document.h"
#include "rapidjson/pointer.h"
#include <Rendering/Renderer/GL/Resources/Types.h>

#include <map>
#include <set>

namespace QueryRenderer {

class BaseQueryDataTable {
 public:
  BaseQueryDataTable(QueryDataTableType type, QueryDataTableBaseType baseType) : _type(type), _baseType(baseType) {}
  virtual ~BaseQueryDataTable() {}

  virtual bool hasData() const = 0;
  virtual int numRows(const GpuId& gpuId) = 0;
  virtual bool hasAttribute(const std::string& attrName) = 0;
  virtual std::set<std::string> getAllAttrNames() const = 0;
  virtual QueryBufferWkPtr getAttributeDataBuffer(const GpuId& gpuId, const std::string& attrName) = 0;
  virtual std::map<GpuId, QueryBufferWkPtr> getAttributeDataBuffers(const std::string& attrName) = 0;
  virtual QueryDataType getAttributeType(const std::string& attrName) = 0;
  virtual ::Rendering::GL::Resources::GLBufferAttrType getAttributeGLType(const std::string& attrName) = 0;
  virtual ::Rendering::GL::Resources::GLBufferLayoutShPtr getAttributeGLDataLayout(const std::string& attrName) = 0;

  QueryDataTableType getType() const { return _type; }
  QueryDataTableBaseType getBaseType() const { return _baseType; }

  virtual std::set<GpuId> getUsedGpuIds() const = 0;

 protected:
  QueryDataTableType _type;
  QueryDataTableBaseType _baseType;

  std::string _printInfo() const { return "table type: " + to_string(_baseType) + ", data type: " + to_string(_type); }

 private:
  virtual bool _initGpuResources(const RootCacheShPtr& qrmPerGpuDataPtr) = 0;
  virtual void _markForDeletion() {}

  friend class QueryRendererContext;
  friend class QueryRenderer;
};

class BaseQueryDataTableJSON : public JSONRefObject {
 public:
  BaseQueryDataTableJSON(const QueryRendererContextShPtr& ctx,
                         const std::string& name,
                         const rapidjson::Value& obj,
                         const rapidjson::Pointer& objPath);
  virtual ~BaseQueryDataTableJSON() {}

  bool updateFromJSONObj(const rapidjson::Value& obj, const rapidjson::Pointer& objPath);

  virtual operator std::string() const = 0;

 protected:
  QueryRendererContextShPtr _ctx;

  std::string _printInfo() const;

  virtual void _evalToJSONInternal(rapidjson::Writer<rapidjson::StringBuffer>& writer) const {
    THROW_RUNTIME_EX(std::string(*this) + ": Evaluate data table to JSON is not supported.");
  }

 private:
  virtual bool _isInternalCacheUpToDate() { return true; }
  virtual void _updateFromJSONObj(const rapidjson::Value& obj,
                                  const rapidjson::Pointer& objPath,
                                  const bool force = false) = 0;
  virtual void _postJSONUpdate() {}

  friend class QueryRendererContext;
};

class BaseQueryDataTableSQL {
 public:
  BaseQueryDataTableSQL(const std::string& tableName = "", const std::string& sqlQueryStr = "");
  virtual ~BaseQueryDataTableSQL() {}

  int32_t getPrimaryTableId() const;
  std::string getPrimaryTableName() const { return (_tableNames.size() ? _tableNames[0] : ""); }
  const std::vector<std::string>& getTablesRef() const { return _tableNames; }
  std::string getSqlQueryStr() const { return _sqlQueryStr; }

 protected:
  NPRQueryCacheShPtr _queryCachePtr;
  std::vector<TableId> _tableIds;
  std::vector<std::string> _tableNames;
  std::string _sqlQueryStr;

  std::string _printInfo() const {
    std::string tableStr = (_tableNames.size() ? _tableNames[0] : "");
    for (size_t i = 1; i < _tableNames.size(); ++i) {
      tableStr += ", " + _tableNames[i];
    }
    return "sqlQuery: " + _sqlQueryStr + ", tables: " + tableStr;
  }
};

class BaseQueryDataTableSQLJSON : public BaseQueryDataTableJSON, public BaseQueryDataTableSQL {
 public:
  BaseQueryDataTableSQLJSON(const QueryRendererContextShPtr& ctx,
                            const std::string& name,
                            const rapidjson::Value& obj,
                            const rapidjson::Pointer& objPath,
                            const RenderQuerySpecialtyType renderQueryTyoe);

  virtual ~BaseQueryDataTableSQLJSON() {}

  virtual QueryDataLayoutShPtr getVboQueryDataLayout() const { return _vboQueryDataLayoutPtr; }
  virtual QueryDataLayoutShPtr getSsboQueryDataLayout() const { return _ssboQueryDataLayoutPtr; }
  ::Rendering::GL::Resources::GLBufferLayoutShPtr getVboGLBufferLayout() const;
  ::Rendering::GL::Resources::GLBufferLayoutShPtr getSsboGLBufferLayout() const;
  const ResultSet* getResultRows() const { return _resultRows.get(); }
  const std::shared_ptr<RowSetMemoryOwner> getRowSetMemoryOwner() const { return _rowSetMemOwner; }

 protected:
  std::string _printInfo() const {
    return BaseQueryDataTableJSON::_printInfo() + ", " + BaseQueryDataTableSQL::_printInfo();
  }

  bool _hasExecutableSql() const;
  bool _executeQuery(const rapidjson::Value* dataObj = nullptr, const std::string& sqlQueryOverride = "");
  virtual void _updateFromJSONObj(const rapidjson::Value& obj,
                                  const rapidjson::Pointer& objPath,
                                  const bool force = false);

  QueryDataLayoutShPtr _vboQueryDataLayoutPtr;
  QueryDataLayoutShPtr _ssboQueryDataLayoutPtr;

 private:
  RenderQuerySpecialtyType _renderQueryType;
  std::shared_ptr<ResultSet> _resultRows;
  std::shared_ptr<RowSetMemoryOwner> _rowSetMemOwner;

  void _clear();
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_DATA_BASEQUERYDATATABLE_H_
