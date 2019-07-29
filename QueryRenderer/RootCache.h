#ifndef QUERYRENDERER_ROOTCACHE_H_
#define QUERYRENDERER_ROOTCACHE_H_

#include "PerGpuData.h"

#include <GfxDriver/ShaderCompiler/Types.h>

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/member.hpp>
#include <boost/multi_index/ordered_index.hpp>
#include <boost/multi_index/sequenced_index.hpp>
#include <boost/multi_index_container.hpp>

#include "QueryEngine/ResultSet.h"
#include "QueryRenderer/Data/QueryLineDataTable.h"
#include "QueryRenderer/Data/QueryPolyDataTable.h"
#include "QueryRenderer/Rendering/QueryBufferPool.h"

namespace QueryRenderer {

class SqlPolyQueryCacheMap {
 public:
  SqlPolyQueryCacheMap(RootCache& prntGpuCache, const size_t maxCacheBytes);
  ~SqlPolyQueryCacheMap() {}

  GpuId getGpuIdForPolyCache(const std::string& polyTableName,
                             const OptionalStr& queryStr = OptionalStr());
  void updateCache(const GpuId gpuId,
                   const std::string& polyTableName,
                   const std::string& queryStr,
                   const std::shared_ptr<ResultSet>& resultPtr,
                   const std::shared_ptr<RowSetMemoryOwner>& rowSetMemOwnerPtr,
                   const bool couldRunInSitu,
                   const PolyTableByteData& initTableData,
                   const QueryDataLayoutShPtr& vertLayoutPtr,
                   const QueryDataLayoutShPtr& ssboLayoutPtr,
                   const bool useLegacyCache);

  void deleteCache(const std::string& polyTableName,
                   const OptionalStr& queryStr = OptionalStr());
  void clear() {
    _polyCaches.clear();
    _polyTableMap.clear();
  }
  PolyTableByteData getPolyBufferByteData(const GpuId gpuId,
                                          const std::string& polyTableName,
                                          const std::string& queryStr) const;
  PolyTableDataInfo getPolyBufferData(const GpuId gpuId,
                                      const std::string& polyTableName,
                                      const std::string& queryStr) const;
  PolyTableLayoutInfo getPolyBufferLayoutData(const std::string& polyTableName,
                                              const std::string& queryStr) const;

  PolyCudaHandles getCudaHandlesPreQuery(GpuId gpuId,
                                         const std::string& polyTableName,
                                         const std::string& queryStr);
  PolyBufferPtrs getBufferPtrsPreQuery(GpuId gpuId,
                                       const std::string& polyTableName,
                                       const std::string& queryStr);

  void setRowsAndPolysPerRenderGroup(
      const GpuId gpuId,
      const std::string& polyTableName,
      const std::string& queryStr,
      RowsAndPolysPerRenderGroupUqPtr&& rowsAndPolysPerRenderGroup);
  void setFirstVertPerRow(const GpuId gpuId,
                          const std::string& polyTableName,
                          FirstVertPerRow&& firstVertPerRowMoved);

  const FirstVertPerRow& getFirstVertPerRow(const GpuId gpuId,
                                            const std::string& polyTableName) const;

  void updateCachePostQuery(GpuId gpuId,
                            const std::string& polyTableName,
                            const std::string& queryStr,
                            const QueryDataLayoutShPtr& ssboLayoutPtr,
                            const QueryDataLayoutShPtr& vertLayoutPtr = nullptr);

  SqlQueryPolyDataTableCacheShPtr getPolyTableCache(const std::string& polyTableName,
                                                    const std::string& queryStr);
  void notifyCacheRelease(const SqlQueryPolyDataTableCacheShPtr& releasedCachePtr,
                          const std::string* swapQueryStr = nullptr);

  void notifyCacheToBeUsed(const std::string& tableName, const std::string& queryStr);

  bool hasCache(const std::string& tableName) const;
  bool hasCache(const std::string& tableName, const GpuId gpuId) const;
  bool hasCache(const std::string& tableName, const std::string& queryStr) const;
  bool hasCache(const std::string& tableName,
                const std::string& queryStr,
                const GpuId gpuId) const;

  void clearOverflowBuffers();

 private:
  static size_t buildSqlHash(const std::string& queryStr) {
    return std::hash<std::string>{}(queryStr);
  }

  struct PolySqlCache {
    SqlQueryPolyDataTableCacheShPtr sqlPolyDataTablePtr;
    size_t totalUsedBytes;
    std::chrono::milliseconds lastUsedTime;

    PolySqlCache(const SqlQueryPolyDataTableCacheShPtr& sqlPolyDataTablePtr)
        : sqlPolyDataTablePtr(sqlPolyDataTablePtr), totalUsedBytes(0) {
      lastUsedTime = getCurrentTimeMS();
    }

    std::string getSqlQueryStr() const {
      return sqlPolyDataTablePtr->getSqlQueryStrRef();
    }
  };

  struct ChangeLastUsedTime {
    ChangeLastUsedTime() : new_time(getCurrentTimeMS()) {}
    void operator()(PolySqlCache& cache) { cache.lastUsedTime = new_time; }

   private:
    std::chrono::milliseconds new_time;
  };

  struct ChangeTotalUsedBytes {
    ChangeTotalUsedBytes(size_t byteDiff) : byteDiff(byteDiff) {}
    void operator()(PolySqlCache& cache) { cache.totalUsedBytes += byteDiff; }

   private:
    int64_t byteDiff;
  };

  struct CachePtrTag {};
  struct CacheSqlTag {};
  struct CacheLastUsedTimeTag {};

  using PolySqlCacheMap = ::boost::multi_index_container<
      PolySqlCache,
      ::boost::multi_index::indexed_by<
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<CachePtrTag>,
              ::boost::multi_index::member<PolySqlCache,
                                           SqlQueryPolyDataTableCacheShPtr,
                                           &PolySqlCache::sqlPolyDataTablePtr>>,

          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<CacheSqlTag>,
              ::boost::multi_index::const_mem_fun<PolySqlCache,
                                                  std::string,
                                                  &PolySqlCache::getSqlQueryStr>>,

          ::boost::multi_index::ordered_non_unique<
              ::boost::multi_index::tag<CacheLastUsedTimeTag>,
              ::boost::multi_index::member<PolySqlCache,
                                           std::chrono::milliseconds,
                                           &PolySqlCache::lastUsedTime>>>>;

  using SqlCache_by_ptr = PolySqlCacheMap::index<CachePtrTag>::type;
  using SqlCache_by_sql = PolySqlCacheMap::index<CacheSqlTag>::type;
  using SqlCache_by_lastTime = PolySqlCacheMap::index<CacheLastUsedTimeTag>::type;

  class PerGpuData;

  struct PolyVertCache {
    QueryVertexBufferShPtr vbo;
    QueryIndexBufferShPtr ibo;
    PolySqlCacheMap sqlCacheMap;
    PerGpuData* perGpuDataPtr;
    std::string polyTableName;
    size_t totalUsedBytes;
    bool isOverflow;
    FirstVertPerRow firstVertPerRow;

    explicit PolyVertCache(PerGpuData* perGpuDataPtr,
                           const std::string& polyTableName,
                           const bool isOverflow)
        : perGpuDataPtr(perGpuDataPtr)
        , polyTableName(polyTableName)
        , totalUsedBytes(0)
        , isOverflow(isOverflow) {}

    std::chrono::milliseconds getLastUpdateTime() const {
      if (sqlCacheMap.size()) {
        auto& sqlLookup = sqlCacheMap.get<CacheLastUsedTimeTag>();
        return sqlLookup.rbegin()->lastUsedTime;
      }
      return std::chrono::milliseconds(0);
    }

    void setFirstVertPerRow(FirstVertPerRow&& firstVertPerRowMoved) {
      // copy first vert per row info (which must be passed in)
      // use std::move for an in-place "copy" to avoid double memory
      // the source array will be emptied
      firstVertPerRow = std::move(firstVertPerRowMoved);
    }
  };

  struct CachePolyTag {};
  struct CachePolyPtrTag {};
  using PolyCacheMap = ::boost::multi_index_container<
      std::shared_ptr<PolyVertCache>,
      ::boost::multi_index::indexed_by<
          ::boost::multi_index::hashed_non_unique<
              ::boost::multi_index::tag<CachePolyTag>,
              ::boost::multi_index::
                  member<PolyVertCache, std::string, &PolyVertCache::polyTableName>>,
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<CachePolyPtrTag>,
              ::boost::multi_index::identity<std::shared_ptr<PolyVertCache>>>>>;

  using PolyCache_by_tablename = PolyCacheMap::index<CachePolyTag>::type;
  using PolyCache_by_ptr = PolyCacheMap::index<CachePolyPtrTag>::type;

  class PerGpuData : public BasePerGpuData {
   public:
    PolyCacheMap polyCacheMap;
    PolyCacheMap overflowPolyMap;
    size_t totalCachedUsedBytes;
    size_t totalUsedBytes;

    explicit PerGpuData(RootPerGpuData& rootData)
        : BasePerGpuData(rootData), totalCachedUsedBytes(0), totalUsedBytes(0) {}

    ~PerGpuData() override {
      // need to make active to properly delete gpu resources
      // TODO(croot): reset to previously active renderer?
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&getDeviceContext(), false);
    }
  };

  using PerGpuDataMap = std::map<GpuId, PerGpuData>;

  PerGpuDataMap _polyCaches;
  PolyCacheMap _polyTableMap;

  RootCache& prntGpuCache;
  const size_t _maxCacheBytes;

  static const std::chrono::milliseconds maxRsrcIdleTime;
  static size_t _inactivatePolyDataTableCaches(
      SqlPolyQueryCacheMap::PerGpuData& gpuData,
      BaseQueryPolyDataTable::PerGpuData& cacheBuffers,
      const bool deleteRsrc,
      const QueryVertexBuffer* polyTableVbo);

  static size_t _inactivatePolyDataTable(SqlPolyQueryCacheMap::PerGpuData& gpuData,
                                         SqlQueryPolyDataTableCache& sqlPolyDataTablePtr,
                                         const bool deleteRsrc,
                                         const QueryVertexBuffer* polyTableVbo);

  static size_t _inactivatePolyVertCache(SqlPolyQueryCacheMap::PerGpuData& gpuData,
                                         PolyVertCache& polyVertCache,
                                         const bool deleteRsrc);

  static bool _cleanOldCachesToMakeRoom(SqlPolyQueryCacheMap::PerGpuData& gpuData,
                                        PolyCacheMap& polyTableMap,
                                        const size_t maxNumBytes,
                                        const std::chrono::milliseconds& cutoffTime,
                                        const std::string* polyTableNameToKeep = nullptr,
                                        const bool force = false);

  static void _clearOverflowBuffers(SqlPolyQueryCacheMap::PerGpuData& gpuData,
                                    PolyCacheMap& polyTableMap);

  static std::tuple<bool, PolyCacheMap::iterator, SqlCache_by_sql::iterator> _getSqlItr(
      const PolyCacheMap& polyMap,
      const std::string& polyTableName,
      const std::string& queryStr);

  static std::tuple<bool, PolyCacheMap::iterator, SqlCache_by_sql::iterator> _getSqlItr(
      const SqlPolyQueryCacheMap::PerGpuData* gpuData,
      const std::string& polyTableName,
      const std::string& queryStr);
};

struct RowIdHitTestOffsetData {
  RowIdHitTestOffsetData(const std::string& in_sql_str,
                         const PhysicalTableInfoContainer& used_tables,
                         const TargetEntries& result_targets);

  RowIdHitTestOffsetData() = delete;
  RowIdHitTestOffsetData(const RowIdHitTestOffsetData&) = delete;

  const std::vector<const Analyzer::TargetEntry*> rowid_cols;
  const std::vector<const SelectedTableInfo*> rowid_tables;
  const std::vector<uint32_t> rowid_offsets;
  const std::string& sql_str;

  HitTestTableContainer unpackRowId(const int64_t rowid_to_unpack,
                                    const PhysicalTableInfoContainer& used_tables) const;
};

struct QueryResultCacheItem {
  TableId tableId;
  std::string sqlStr;
  size_t cachedBytes;
  std::shared_ptr<ResultSet> results;
  TargetEntries resultTargets;
  std::shared_ptr<SQLSelectedTableContainer> usedTablesInQuery;
  std::unique_ptr<RowIdHitTestOffsetData> rowidOffsetData;
  bool couldRunInSitu;  // true if the query could be run in-situ, this can be used to
                        // determine, along with the size of usedTablesInQuery, as a
                        // reasonable way to determine if the query was a projection
                        // query, which is used during hit-testing:
                        // MapDRenderHandler::get_result_row_for_pixel
  std::chrono::milliseconds lastUsedTime;

  explicit QueryResultCacheItem(
      const TableId tableId,
      const std::string& sqlStr,
      const size_t numBytes,
      const std::shared_ptr<ResultSet>& results,
      TargetEntries&& inResultTargets,
      const std::shared_ptr<SQLSelectedTableContainer>& usedTablesInQuery,
      const bool couldRunInSitu)
      : tableId(tableId)
      , sqlStr(sqlStr)
      , cachedBytes(numBytes)
      , results(results)
      , resultTargets(inResultTargets)
      , usedTablesInQuery(usedTablesInQuery)
      , couldRunInSitu(couldRunInSitu)
      , lastUsedTime(getCurrentTimeMS()) {
    if (!results || results->isExplain()) {  // no results, so build the offset data
      rowidOffsetData = std::make_unique<RowIdHitTestOffsetData>(
          sqlStr, usedTablesInQuery->phys_tables, resultTargets);
    }
  }

  bool hasResults() const { return results && results->isExplain(); }
  bool isProjectionQuery() const { return !hasResults() || couldRunInSitu; }
};

class QueryResultCache {
 public:
  static const TableId emptyTableId;

  QueryResultCache() : _totalCachedBytes(0) {}

  QueryResultCacheItemShPtr addQueryResultToCache(
      const std::string& sqlStr,
      const std::shared_ptr<ResultSet>& results,
      TargetEntries&& resultRowShape,
      const std::shared_ptr<SQLSelectedTableContainer>& usedTablesInQuery,
      const bool couldRunInSitu);

  QueryResultCacheItemShPtr updateQueryResultsInCache(
      const std::string& sqlStr,
      const std::shared_ptr<ResultSet>& results,
      TargetEntries&& resultRowShape);

  void removeQueryResultsFromCache(const QueryResultCacheItemShPtr& cache_ptr);
  void clear();

  bool hasQueryCache(const std::string& sqlStr);

  HitTestCacheResults getQueryCacheResults(
      const Catalog_Namespace::Catalog& cat,
      const TableId table_id,
      const int64_t rowid_to_unpack,
      const ResultSet::GeoReturnType geo_return_type) const;

 private:
  static const std::chrono::milliseconds maxCacheIdleTime;

  size_t _totalCachedBytes;

  struct TableIdTag {};
  struct SqlStrTag {};
  struct QueryResultItemPtrTag {};

  struct UpdateCacheResults {
    UpdateCacheResults(const std::shared_ptr<ResultSet>& results,
                       TargetEntries&& resultTargets,
                       const size_t numBytes,
                       bool udpateTime = true);

    void operator()(QueryResultCacheItemShPtr& renderCache);

   private:
    std::chrono::milliseconds new_time;
    std::shared_ptr<ResultSet> new_results;
    TargetEntries new_result_targets;
    size_t new_size;
    bool update_time;
  };

  struct UpdateCacheGeoReturnType {
    UpdateCacheGeoReturnType(const ResultSet::GeoReturnType geo_return_type)
        : geo_return_type_(geo_return_type) {}
    void operator()(QueryResultCacheItemShPtr& renderCache);

   private:
    ResultSet::GeoReturnType geo_return_type_;
  };

  using QueryResultMap = ::boost::multi_index_container<
      QueryResultCacheItemShPtr,
      ::boost::multi_index::indexed_by<
          ::boost::multi_index::ordered_unique<
              ::boost::multi_index::tag<TableIdTag>,
              ::boost::multi_index::
                  member<QueryResultCacheItem, TableId, &QueryResultCacheItem::tableId>>,
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<SqlStrTag>,
              ::boost::multi_index::member<QueryResultCacheItem,
                                           decltype(QueryResultCacheItem::sqlStr),
                                           &QueryResultCacheItem::sqlStr>>,
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<QueryResultItemPtrTag>,
              ::boost::multi_index::identity<QueryResultCacheItemShPtr>>>>;

  using QueryResultMap_by_SqlStr = QueryResultMap::index<SqlStrTag>::type;
  using QueryResultMap_by_Pointer = QueryResultMap::index<QueryResultItemPtrTag>::type;

  mutable QueryResultMap _queryResultMap;

  TableId _getNextUnusedTableId();
  void _purgeUnusedCaches();
};

class RootCache : private boost::noncopyable {
 public:
  RootCache(const QueryRenderManager& qrm,
            const int32_t numGpus,
            const int32_t startGpu,
            const size_t renderMemBytes,
            const size_t renderPolyCacheBytes,
            const size_t numSamples);
  ~RootCache();

  // Handle lazy initialization
  void init(GfxDriver::DriverInstance& gfxDriver);

  // Clear memory resources
  void clearGpuMemory();
  void clearCpuMemory();

  inline RootPerGpuDataMap& getRootPerGpuData() { return perGpuData; }
  inline const RootPerGpuDataMap& getRootPerGpuData() const { return perGpuData; }
  inline RootPerGpuData* getGpuData(GpuId gpuId) const {
    auto itr = perGpuData.find(gpuId);
    return itr != perGpuData.end() ? (*itr).get() : nullptr;
  }

  bool hasPolyTableGpuCache(const std::string& tableName) const {
    if (!polyCacheMap) {
      return false;
    }
    return polyCacheMap->hasCache(tableName);
  }
  bool hasPolyTableGpuCache(const std::string& tableName, const GpuId gpuId) const {
    if (!polyCacheMap) {
      return false;
    }
    return polyCacheMap->hasCache(tableName, gpuId);
  }

  bool hasPolyTableGpuCache(const std::string& tableName,
                            const std::string& sqlStr) const {
    if (!polyCacheMap) {
      return false;
    }
    return polyCacheMap->hasCache(tableName, sqlStr);
  }

  bool hasPolyTableGpuCache(const std::string& tableName,
                            const std::string& sqlStr,
                            const GpuId gpuId) const {
    if (!polyCacheMap) {
      return false;
    }
    return polyCacheMap->hasCache(tableName, sqlStr, gpuId);
  }

  GpuId getStartGpuId() const;

  const GfxDriver::ShaderManager& getShaderManager() const;
  const QueryRenderer& getRenderer() const;

  QueryRenderCompositor* getCompositorPtr() { return compositorPtr.get(); }
  DistributedRenderBufferCompositor* getDistributedCompositor(
      const QueryRendererContext& ctx);

  GpuId getCompositorGpuId() const;
  inline int32_t getRenderMemBytes() const { return renderMemBytes; }
  inline size_t getNumSamples() const { return numSamples; }
  inline SqlPolyQueryCacheMap& getPolyCacheMap() {
    CHECK(polyCacheMap);
    return *polyCacheMap;
  }
  inline SqlPolyQueryCacheMap* getPolyCacheMapPtr() { return polyCacheMap.get(); }
  inline const SqlPolyQueryCacheMap* getPolyCacheMapPtr() const {
    return polyCacheMap.get();
  }
  inline QueryResultCache& getRenderQueryCacheMap() { return renderQueryCacheMap; }
  inline const QueryResultCache& getRenderQueryCacheMap() const {
    return renderQueryCacheMap;
  }

 private:
  const QueryRenderManager& render_mgr_;
  RootPerGpuDataMap perGpuData;
  QueryRenderCompositorUqPtr compositorPtr;
  DistributedRenderBufferCompositorUqPtr distCompPtr;

  std::unique_ptr<SqlPolyQueryCacheMap> polyCacheMap;

  const int32_t numGpus;
  const int32_t startGpu;
  const size_t renderMemBytes;
  const size_t renderPolyCacheBytes;
  const size_t numSamples;
  QueryResultCache renderQueryCacheMap;

  bool _isInitialized() const;
  void _initCachesAndResources();
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_ROOTCACHE_H_
