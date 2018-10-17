#ifndef QUERYRENDERER_DATA_BASEQUERYDATATABLE_H_
#define QUERYRENDERER_DATA_BASEQUERYDATATABLE_H_

#include "../Interop/Types.h"
#include "../JSONRefObject.h"
#include "../RenderQueryExecuteTypes.h"
#include "../Types.h"
#include "Types.h"

#include <GfxDriver/Drivers/GL/Resources/Types.h>
#include "rapidjson/document.h"
#include "rapidjson/pointer.h"

#include <map>
#include <set>

namespace QueryRenderer {

class BaseQueryDataTable {
 public:
  BaseQueryDataTable(QueryDataTableType type, QueryDataTableBaseType baseType)
      : _type(type), _baseType(baseType) {}
  virtual ~BaseQueryDataTable() {}

  virtual bool hasData() const = 0;
  virtual int numRows(const GpuId& gpuId) = 0;
  virtual bool hasAttribute(const std::string& attrName) const = 0;
  virtual std::set<std::string> getAllAttrNames() const = 0;
  virtual QueryBufferWkPtr getAttributeDataBuffer(const GpuId& gpuId,
                                                  const std::string& attrName) = 0;
  virtual std::map<GpuId, QueryBufferWkPtr> getAttributeDataBuffers(
      const std::string& attrName) = 0;
  virtual SQLTypeInfo getAttributeTypeInfo(const std::string& attrName) const = 0;
  virtual QueryDataType getAttributeType(const std::string& attrName) const = 0;
  virtual ::GfxDriver::GL::GLBufferAttrType getAttributeGLType(
      const std::string& attrName) const = 0;
  virtual ::GfxDriver::GL::GLBufferLayoutShPtr getAttributeGLDataLayout(
      const std::string& attrName) = 0;

  QueryDataTableType getType() const { return _type; }
  QueryDataTableBaseType getBaseType() const { return _baseType; }

  virtual std::set<GpuId> getUsedGpuIds() const = 0;

 protected:
  QueryDataTableType _type;
  QueryDataTableBaseType _baseType;

  std::string _printInfo() const {
    return "table type: " + to_string(_baseType) + ", data type: " + to_string(_type);
  }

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

  virtual bool jsonNeedsUpdating() const { return false; }

  virtual operator std::string() const = 0;

 protected:
  QueryRendererContextShPtr _ctx;

  std::string _printInfo() const;

  virtual void _evalToJSONInternal(
      rapidjson::Writer<rapidjson::StringBuffer>& writer) const {
    THROW_RUNTIME_EX(std::string(*this) +
                     ": Evaluate data table to JSON is not supported.");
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
  BaseQueryDataTableSQL() : _allTableInfo(new std::vector<DBTableInfo>()) {}
  virtual ~BaseQueryDataTableSQL() {}

  int32_t getPrimaryTableId() const;
  std::string getPrimaryTableName() const {
    CHECK(_allTableInfo);
    return (_allTableInfo->size() ? (*_allTableInfo)[0].tableName : "");
  }
  const std::vector<DBTableInfo>& getAllTableInfoRef() const {
    CHECK(_allTableInfo);
    return *_allTableInfo;
  }
  std::string getSqlQueryStr() const { return _sqlQueryStr; }

 protected:
  NPRQueryCacheShPtr _queryCachePtr;
  std::shared_ptr<std::vector<DBTableInfo>> _allTableInfo;
  std::string _sqlQueryStr;

  std::string _printInfo() const {
    CHECK(_allTableInfo);
    std::string tableStr = (_allTableInfo->size() ? (*_allTableInfo)[0].tableName : "");
    for (const auto& table_info : *_allTableInfo) {
      tableStr += ", " + table_info.tableName;
    }
    return "sqlQuery: " + _sqlQueryStr + ", tables: " + tableStr;
  }
};

class BaseQueryDataTableSQLJSON : public BaseQueryDataTableJSON,
                                  public BaseQueryDataTableSQL {
 public:
  BaseQueryDataTableSQLJSON(const QueryRendererContextShPtr& ctx,
                            const std::string& name,
                            const rapidjson::Value& obj,
                            const rapidjson::Pointer& objPath,
                            const RenderQuerySpecialtyType renderQueryType);

  virtual ~BaseQueryDataTableSQLJSON() {}

  virtual QueryDataLayoutShPtr getVboQueryDataLayout() const {
    return _vboQueryDataLayoutPtr;
  }
  virtual QueryDataLayoutShPtr getSsboQueryDataLayout() const {
    return _ssboQueryDataLayoutPtr;
  }
  ::GfxDriver::GL::GLBufferLayoutShPtr getVboGLBufferLayout() const;
  ::GfxDriver::GL::GLBufferLayoutShPtr getSsboGLBufferLayout() const;
  const ResultSet* getResultRows() const { return _resultRows.get(); }
  const std::shared_ptr<RowSetMemoryOwner> getRowSetMemoryOwner() const {
    return _rowSetMemOwner;
  }

  inline bool couldRunInSitu() const { return _query_could_run_in_situ; }

 protected:
  std::string _printInfo() const {
    return BaseQueryDataTableJSON::_printInfo() + ", " +
           BaseQueryDataTableSQL::_printInfo();
  }

  bool _hasExecutableSql() const;
  static NPRQueryCacheShPtr _addNonInSituResultsToHitTestCache(
      RootCacheShPtr&& rootCache,
      const std::shared_ptr<ResultSet>& results,
      const std::string& sqlQuery,
      const std::vector<TargetMetaInfo>&& targetMetaInfo,
      const std::shared_ptr<std::vector<DBTableInfo>>& allTableInfo,
      const bool couldRunInSitu);
  bool _executeQuery(const rapidjson::Value* dataObj = nullptr,
                     const std::string& sqlQueryOverride = "");
  virtual void _updateFromJSONObj(const rapidjson::Value& obj,
                                  const rapidjson::Pointer& objPath,
                                  const bool force = false);

  QueryDataLayoutShPtr _vboQueryDataLayoutPtr;
  QueryDataLayoutShPtr _ssboQueryDataLayoutPtr;
  RenderQuerySpecialtyType _renderQueryType;

  std::shared_ptr<ResultSet> _resultRows;
  std::shared_ptr<RowSetMemoryOwner> _rowSetMemOwner;

  bool _query_was_in_situ;
  bool _query_could_run_in_situ;

 private:
  void _clear(const bool clear_row_set_mem_owner);
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_DATA_BASEQUERYDATATABLE_H_
