#ifndef QUERYRENDERER_DATA_BASEQUERYDATATABLE_H_
#define QUERYRENDERER_DATA_BASEQUERYDATATABLE_H_

#include "../Interface/RenderQueryExecutorInterface.h"
#include "../Interface/SqlSelectedTableInfo.h"
#include "../Interop/Types.h"
#include "../JSONRefObject.h"
#include "../Types.h"
#include "../Utils/RapidJSONUtils.h"
#include "Types.h"

#include <GfxDriver/Drivers/GL/Resources/Types.h>
#include <Shared/Rendering/RenderQueryOptions.h>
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
  virtual ::GfxDriver::BufferAttrType getAttributeGLType(
      const std::string& attrName) const = 0;
  virtual ::GfxDriver::BufferLayoutShPtr getAttributeGLDataLayout(
      const std::string& attrName) = 0;

  QueryDataTableType getType() const { return _type; }
  QueryDataTableBaseType getBaseType() const { return _baseType; }

  virtual std::set<GpuId> getUsedGpuIds() const = 0;

 protected:
  QueryDataTableType _type;
  QueryDataTableBaseType _baseType;

 private:
  virtual bool _initGpuResources(const GlobalRenderContext& globalContext) = 0;
  virtual void _markForDeletion() {}

  friend class QueryRendererContext;
  friend class VegaParser;
};

class BaseQueryDataTableJSON : public JSONRefObject {
 public:
  BaseQueryDataTableJSON(QueryRendererContext& ctx,
                         const std::string& name,
                         const JSONLocation& json_loc);
  ~BaseQueryDataTableJSON() override {}

  bool updateFromJSONObj(const JSONLocation& json_loc, const bool force = false);

  virtual bool jsonNeedsUpdating() const { return false; }

 protected:
  void _toJSONInternal(rapidjson::Value& obj,
                       rapidjson::Document::AllocatorType& allocator) const final {
    THROW_RUNTIME_EX(
        createJSONRefError("Evaluating data table to JSON is not currently supported."));
  }

  virtual void _postJSONUpdate() {}
  virtual void _postSceneGraphUpdate() {}

 private:
  virtual bool _isInternalCacheUpToDate() { return true; }
  virtual void _updateFromJSONObj(const JSONLocation& json_loc,
                                  const bool force = false) = 0;

  friend class QueryRendererContext;
};

class BaseQueryDataTableSQL {
 public:
  BaseQueryDataTableSQL()
      : _allTableInfo(std::make_shared<SQLSelectedTableContainer>()) {}

  virtual ~BaseQueryDataTableSQL() {}

  int32_t getPrimaryTableId() const;
  std::string getPrimaryTableName() const {
    CHECK(_allTableInfo);
    return (_allTableInfo->phys_tables.size() ? (*_allTableInfo).phys_tables[0].table_name
                                              : "");
  }
  const SQLSelectedTableContainer& getAllTableInfoRef() const {
    CHECK(_allTableInfo);
    return *_allTableInfo;
  }
  std::string getSqlQueryStr() const { return _sqlQueryStr; }

  const RowIdHitTestOffsetData* getRowIdOffsetData() const;

 protected:
  QueryResultCacheItemShPtr _queryCachePtr;
  std::shared_ptr<SQLSelectedTableContainer> _allTableInfo;
  std::string _sqlQueryStr;
  RenderQueryOptions _queryOpts;
};

class BaseQueryDataTableSQLJSON : public BaseQueryDataTableJSON,
                                  public BaseQueryDataTableSQL {
 public:
  BaseQueryDataTableSQLJSON(QueryRendererContext& ctx,
                            const std::string& name,
                            const JSONLocation& json_loc,
                            const RenderQuerySpecialtyType renderQueryType);

  ~BaseQueryDataTableSQLJSON() override;

  virtual QueryDataLayoutShPtr getVboQueryDataLayout() const {
    return _vboQueryDataLayoutPtr;
  }
  virtual QueryDataLayoutShPtr getSsboQueryDataLayout() const {
    return _ssboQueryDataLayoutPtr;
  }
  ::GfxDriver::BufferLayoutShPtr getVboGLBufferLayout() const;
  ::GfxDriver::BufferLayoutShPtr getSsboGLBufferLayout() const;
  const ResultSet* getResultRows() const { return _resultRows.get(); }
  const std::shared_ptr<RowSetMemoryOwner> getRowSetMemoryOwner() const {
    return _rowSetMemOwner;
  }

  inline bool couldRunInSitu() const { return _query_could_run_in_situ; }

  inline bool hasLayoutChanged(const QDTLayoutChangedFlags layout_change_type) const {
    return (_layoutChangedFlags & layout_change_type) != QDTLayoutChangedFlags::kNone;
  }

 protected:
  bool _hasExecutableSql() const;
  void _addNonInSituResultsToHitTestCache(
      const std::shared_ptr<ResultSet>& results,
      const std::string& sql_query,
      TargetEntries&& target_meta_info,
      const std::shared_ptr<SQLSelectedTableContainer>& all_table_info,
      const bool could_run_insitu);
  bool _executeQuery(const JSONLocation* json_loc,
                     const OptionalStr& sqlQueryOverride = OptionalStr(),
                     const bool force_noninsitu_render = false);
  void _updateFromJSONObj(const JSONLocation& json_loc,
                          const bool force = false) override;
  virtual void _postSceneGraphUpdate() override;

  QueryDataLayoutShPtr _vboQueryDataLayoutPtr;
  QueryDataLayoutShPtr _ssboQueryDataLayoutPtr;
  RenderQuerySpecialtyType _renderQueryType;

  std::shared_ptr<ResultSet> _resultRows;
  std::shared_ptr<RowSetMemoryOwner> _rowSetMemOwner;

  bool _query_was_in_situ;
  bool _query_could_run_in_situ;
  QDTLayoutChangedFlags _layoutChangedFlags;

 private:
  void _clear(const bool clear_row_set_mem_owner);
  void _clearQueryCache();
  void _compareLayoutsAndUpdateChangedFlags(
      const QDTLayoutChangedFlags layout_change_type,
      const QueryDataLayout* orig_layout,
      const QueryDataLayout* curr_layout);
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_DATA_BASEQUERYDATATABLE_H_
