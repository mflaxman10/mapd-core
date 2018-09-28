#ifndef QUERYRENDERER_ROOTCACHE_H_
#define QUERYRENDERER_ROOTCACHE_H_

#include "Data/QueryLineDataTable.h"
#include "Data/QueryPolyDataTable.h"
#include "GfxDriver/ShaderCompiler/Types.h"
#include "PerGpuData.h"
#include "QueryEngine/ResultSet.h"
#include "Rendering/QueryBufferPool.h"

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/member.hpp>
#include <boost/multi_index/ordered_index.hpp>
#include <boost/multi_index/sequenced_index.hpp>
#include <boost/multi_index_container.hpp>

namespace QueryRenderer {

class SqlPolyQueryCacheMap {
 public:
  SqlPolyQueryCacheMap(RootCache* prntGpuCache, const size_t maxCacheBytes);
  ~SqlPolyQueryCacheMap() {}

  GpuId getGpuIdForPolyTableCache(const std::string& polyTableName);
  void updateCache(const RootCacheShPtr& qrmGpuCache,
                   const GpuId gpuId,
                   const std::string& polyTableName,
                   const std::string& queryStr,
                   const std::shared_ptr<ResultSet>& resultPtr,
                   const std::shared_ptr<RowSetMemoryOwner>& rowSetMemOwnerPtr,
                   const bool couldRunInSitu,
                   const PolyTableByteData& initTableData,
                   const QueryDataLayoutShPtr& vertLayoutPtr,
                   const QueryDataLayoutShPtr& ssboLayoutPtr);

  void deleteCache(const std::string& polyTableName, const std::string& queryStr = "");
  void clear() {
    _polyCaches.clear();
    _polyTableMap.clear();
  }
  PolyTableByteData getPolyBufferByteData(const GpuId gpuId,
                                          const std::string& polyTableName,
                                          const std::string& queryStr);
  PolyTableDataInfo getPolyBufferData(const GpuId gpuId,
                                      const std::string& polyTableName,
                                      const std::string& queryStr);
  PolyTableLayoutInfo getPolyBufferLayoutData(const std::string& polyTableName,
                                              const std::string& queryStr);

  PolyCudaHandles getCudaHandlesPreQuery(const RootCacheShPtr& qrmGpuCache,
                                         GpuId gpuId,
                                         const std::string& polyTableName,
                                         const std::string& queryStr);
  PolyBufferPtrs getBufferPtrsPreQuery(const RootCacheShPtr& qrmGpuCache,
                                       GpuId gpuId,
                                       const std::string& polyTableName,
                                       const std::string& queryStr);

  void setRowsAndPolysPerRenderGroup(
      const RootCacheShPtr& qrmGpuCache,
      const GpuId gpuId,
      const std::string& polyTableName,
      const std::string& queryStr,
      const RowsAndPolysPerRenderGroup& rowsAndPolysPerRenderGroup);
  void setFirstVertPerRow(const GpuId gpuId,
                          const std::string& polyTableName,
                          FirstVertPerRow&& firstVertPerRowMoved);

  const FirstVertPerRow& getFirstVertPerRow(const GpuId gpuId,
                                            const std::string& polyTableName);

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

  typedef ::boost::multi_index_container<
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
                                           &PolySqlCache::lastUsedTime>>>>
      PolySqlCacheMap;

  typedef PolySqlCacheMap::index<CachePtrTag>::type SqlCache_by_ptr;
  typedef PolySqlCacheMap::index<CacheSqlTag>::type SqlCache_by_sql;
  typedef PolySqlCacheMap::index<CacheLastUsedTimeTag>::type SqlCache_by_lastTime;

  struct PerGpuData;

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
      firstVertPerRow = firstVertPerRowMoved;
    }
  };

  struct CachePolyTag {};
  struct CachePolyPtrTag {};
  using PolyCacheMap = ::boost::multi_index_container<
      std::shared_ptr<PolyVertCache>,
      ::boost::multi_index::indexed_by<
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<CachePolyTag>,
              ::boost::multi_index::
                  member<PolyVertCache, std::string, &PolyVertCache::polyTableName>>,
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<CachePolyPtrTag>,
              ::boost::multi_index::identity<std::shared_ptr<PolyVertCache>>>>>;

  using PolyCache_by_tablename = PolyCacheMap::index<CachePolyTag>::type;
  using PolyCache_by_ptr = PolyCacheMap::index<CachePolyPtrTag>::type;

  struct PerGpuData : BasePerGpuData {
    PolyCacheMap polyCacheMap;
    PolyCacheMap overflowPolyMap;
    std::shared_ptr<QueryBufferPool<QueryResultVertexBuffer>> vboPool;
    std::shared_ptr<QueryBufferPool<QueryResultShaderStorageBuffer>> ssboPool;
    std::shared_ptr<QueryBufferPool<QueryResultIndirectVbo>> indvboPool;
    size_t totalCachedUsedBytes;
    size_t totalUsedBytes;

    explicit PerGpuData(const RootPerGpuDataShPtr& rootData)
        : BasePerGpuData(rootData), totalCachedUsedBytes(0), totalUsedBytes(0) {
      auto rsrcMgr = getResourceManagerShPtr();
      vboPool.reset(new QueryBufferPool<QueryResultVertexBuffer>(rsrcMgr));
      ssboPool.reset(new QueryBufferPool<QueryResultShaderStorageBuffer>(rsrcMgr));
      indvboPool.reset(new QueryBufferPool<QueryResultIndirectVbo>(rsrcMgr));
    }

    ~PerGpuData() {
      // need to make active to properly delete gpu resources
      // TODO(croot): reset to previously active renderer?
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(getDeviceContextShPtr().get(),
                                                         false);
    }
  };

  typedef std::map<GpuId, PerGpuData> PerGpuDataMap;

  PerGpuDataMap _polyCaches;
  PolyCacheMap _polyTableMap;

  RootCache* prntGpuCache;
  const size_t _maxCacheBytes;

  static const std::chrono::milliseconds maxRsrcIdleTime;
  static size_t _inactivatePolyDataTableCaches(
      SqlPolyQueryCacheMap::PerGpuData* gpuData,
      BaseQueryPolyDataTable::PerGpuData* cacheBuffers,
      const bool deleteRsrc);

  static size_t _inactivatePolyDataTable(
      SqlPolyQueryCacheMap::PerGpuData* gpuData,
      SqlQueryPolyDataTableCacheShPtr& sqlPolyDataTablePtr,
      const bool deleteRsrc);

  static size_t _inactivatePolyVertCache(SqlPolyQueryCacheMap::PerGpuData* gpuData,
                                         std::shared_ptr<PolyVertCache>& polyVertCache,
                                         const bool deleteRsrc);

  static bool _cleanOldCachesToMakeRoom(SqlPolyQueryCacheMap::PerGpuData* gpuData,
                                        PolyCacheMap* polyTableMap,
                                        const size_t maxNumBytes,
                                        const size_t requiredNumBytes,
                                        const std::chrono::milliseconds& cutoffTime,
                                        const std::string* polyTableNameToKeep = nullptr,
                                        const bool force = false);

  static void _clearOverflowBuffers(SqlPolyQueryCacheMap::PerGpuData* gpuData,
                                    PolyCacheMap& polyTableMap);

  static std::tuple<bool, PolyCacheMap::iterator, SqlCache_by_sql::iterator> _getSqlItr(
      const PolyCacheMap& polyMap,
      const std::string& polyTableName,
      const std::string& queryStr);

  static std::tuple<bool, PolyCacheMap::iterator, SqlCache_by_sql::iterator> _getSqlItr(
      SqlPolyQueryCacheMap::PerGpuData* gpuData,
      const std::string& polyTableName,
      const std::string& queryStr);
};

struct NonProjectionRenderQueryCache {
  TableId tableId;
  std::string sqlStr;
  size_t cachedBytes;
  std::shared_ptr<ResultSet> results;
  std::vector<TargetMetaInfo> resultsRowShape;
  std::shared_ptr<std::vector<DBTableInfo>> usedTablesInQuery;
  bool couldRunInSitu;  // true if the query could be run in-situ, this can be used to
                        // determine, along with the size of usedTablesInQuery, as a
                        // reasonable way to determine if the query was a projection
                        // query, which is used during hit-testing:
                        // MapDRenderHandler::get_result_row_for_pixel
  std::chrono::milliseconds lastUsedTime;

  explicit NonProjectionRenderQueryCache(
      const TableId tableId,
      const std::string& sqlStr,
      const size_t numBytes,
      const std::shared_ptr<ResultSet>& results,
      const std::vector<TargetMetaInfo>&& resultsRowShape,
      const std::shared_ptr<std::vector<DBTableInfo>>& usedTablesInQuery,
      const bool couldRunInSitu)
      : tableId(tableId)
      , sqlStr(sqlStr)
      , cachedBytes(numBytes)
      , results(results)
      , resultsRowShape(resultsRowShape)
      , usedTablesInQuery(usedTablesInQuery)
      , couldRunInSitu(couldRunInSitu)
      , lastUsedTime(getCurrentTimeMS()) {}

  const DBTableInfo& getPrimaryTableInfoRef() const {
    CHECK(usedTablesInQuery);
    RUNTIME_EX_ASSERT(usedTablesInQuery->size() > 0,
                      "Cannot get primary table info for query \"" + sqlStr +
                          "\". There is no table info supplied.");
    return (*usedTablesInQuery)[0];
  }

  bool isProjectionQuery() const {
    CHECK(usedTablesInQuery);
    CHECK(usedTablesInQuery->size());
    return usedTablesInQuery->size() == 1 && couldRunInSitu;
  }
};

class NonProjectionRenderQueryCacheMap {
 public:
  static const TableId emptyTableId;
  static const uint16_t maxQueryTime;  // non-projection queries that take longer than
                                       // maxQueryTime can be cached (given that there's
                                       // enough space)
  explicit NonProjectionRenderQueryCacheMap(const size_t maxTotalCachedBytes)
      : _totalCachedBytes(0), _maxTotalCachedBytes(maxTotalCachedBytes) {}

  size_t getAvailableBytes() const { return _maxTotalCachedBytes - _totalCachedBytes; }

  NPRQueryCacheShPtr addQueryResultToCache(
      const std::string& sqlStr,
      const std::shared_ptr<ResultSet>& results,
      const std::vector<TargetMetaInfo>&& resultRowShape,
      const std::shared_ptr<std::vector<DBTableInfo>>& usedTablesInQuery,
      const bool couldRunInSitu);

  NPRQueryCacheShPtr addQueryOnlyToCache(
      const std::string& sqlStr,
      const std::shared_ptr<std::vector<DBTableInfo>>& usedTablesInQuery,
      const bool couldRunInSitu);

  NPRQueryCacheShPtr updateQueryResultsInCache(
      const std::string& sqlStr,
      const std::shared_ptr<ResultSet>& results,
      const std::vector<TargetMetaInfo>&& resultRowShape);
  NPRQueryCacheShPtr updateQueryResultsInCache(
      const TableId tableId,
      const std::shared_ptr<ResultSet>& results,
      const std::vector<TargetMetaInfo>&& resultRowShape);

  NPRQueryCacheShPtr removeQueryResultsFromCache(const TableId tableId);
  NPRQueryCacheShPtr removeQueryResultsFromCache(const std::string& sqlStr);
  void clear();

  bool hasQueryCache(const std::string& sqlStr);
  bool hasQueryCache(const TableId tableId);

  std::string getQueryForCache(const TableId tableId) const;
  const DBTableInfo& getQueryCachePrimaryTableInfoRef(const TableId tableId) const;

  bool canFitResults(const std::shared_ptr<ResultSet>& newResults);
  bool canFitUpdatedResults(const std::string& sqlStr,
                            const std::shared_ptr<ResultSet>& updatedResults);
  bool canFitUpdatedResults(const TableId tableId,
                            const std::shared_ptr<ResultSet>& updatedResults);

  std::tuple<ResultSet*, std::vector<TargetMetaInfo>*, bool> getQueryCacheResults(
      const TableId tableId,
      const ResultSet::GeoReturnType geo_return_type) const;

 private:
  static const std::chrono::milliseconds maxCacheIdleTime;

  size_t _totalCachedBytes;
  size_t _maxTotalCachedBytes;

  struct TableIdTag {};
  struct SqlStrTag {};

  struct UpdateCacheResults {
    UpdateCacheResults(const std::shared_ptr<ResultSet>& results,
                       const std::vector<TargetMetaInfo>&& resultsRowShape,
                       const size_t numBytes,
                       bool udpateTime = true);

    void operator()(NPRQueryCacheShPtr& renderCache);

   private:
    std::chrono::milliseconds new_time;
    std::shared_ptr<ResultSet> new_results;
    std::vector<TargetMetaInfo> new_results_row_shape;
    size_t new_size;
    bool update_time;
  };

  struct UpdateCacheGeoReturnType {
    UpdateCacheGeoReturnType(const ResultSet::GeoReturnType geo_return_type)
        : geo_return_type_(geo_return_type) {}
    void operator()(NPRQueryCacheShPtr& renderCache);

   private:
    ResultSet::GeoReturnType geo_return_type_;
  };

  typedef ::boost::multi_index_container<
      NPRQueryCacheShPtr,
      ::boost::multi_index::indexed_by<
          ::boost::multi_index::ordered_unique<
              ::boost::multi_index::tag<TableIdTag>,
              ::boost::multi_index::member<NonProjectionRenderQueryCache,
                                           TableId,
                                           &NonProjectionRenderQueryCache::tableId>>,
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<SqlStrTag>,
              ::boost::multi_index::member<NonProjectionRenderQueryCache,
                                           decltype(
                                               NonProjectionRenderQueryCache::sqlStr),
                                           &NonProjectionRenderQueryCache::sqlStr>>>>
      QueryResultMap;

  typedef QueryResultMap::index<SqlStrTag>::type QueryResultMap_by_SqlStr;

  mutable QueryResultMap _queryResultMap;

  TableId _getNextUnusedTableId();
  void _purgeUnusedCaches();
};

struct RootCache {
  std::shared_ptr<RootPerGpuDataMap> perGpuData;
  QueryRenderCompositorShPtr compositorPtr;
  DistributedRenderBufferCompositorShPtr distCompPtr;

  bool useInt64;

  std::shared_ptr<SqlPolyQueryCacheMap> polyCacheMap;

  const int32_t numGpus;
  const int32_t startGpu;
  const size_t renderMemBytes;
  const size_t renderPolyCacheBytes;
  const size_t numSamples;
  NonProjectionRenderQueryCacheMap renderQueryCacheMap;

  RootCache(const int32_t numGpus,
            const int32_t startGpu,
            const size_t renderMemBytes,
            const size_t renderPolyCacheBytes,
            const size_t numSamples,
            const size_t maxCacheSize = 250000000);
  ~RootCache();

  bool isInitialized() const;
  void init(QueryRenderManager* qrm, GfxDriver::DriverInstanceShPtr gfxDriverPtr);
  void initCachesAndRsrcs(QueryRenderManager* qrm);
  void clearGpuMemory();
  void clearCpuMemory();

  bool hasPolyTableGpuCache(const std::string& tableName) {
    if (!polyCacheMap) {
      return false;
    }
    return polyCacheMap->hasCache(tableName);
  }
  bool hasPolyTableGpuCache(const std::string& tableName, const GpuId gpuId) {
    if (!polyCacheMap) {
      return false;
    }
    return polyCacheMap->hasCache(tableName, gpuId);
  }

  bool hasPolyTableGpuCache(const std::string& tableName, const std::string& sqlStr) {
    if (!polyCacheMap) {
      return false;
    }
    return polyCacheMap->hasCache(tableName, sqlStr);
  }

  bool hasPolyTableGpuCache(const std::string& tableName,
                            const std::string& sqlStr,
                            const GpuId gpuId) {
    if (!polyCacheMap) {
      return false;
    }
    return polyCacheMap->hasCache(tableName, sqlStr, gpuId);
  }

  GpuId getStartGpuId() const;
  DistributedRenderBufferCompositorShPtr getDistributedCompositorPtr();
  GpuId getCompositorGpuId() const;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_ROOTCACHE_H_
