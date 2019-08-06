#ifndef QUERYRENDERER_CACHE_POLYCACHE_H_
#define QUERYRENDERER_CACHE_POLYCACHE_H_

#include <memory>
#include <string>

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/ordered_index.hpp>
#include <boost/multi_index_container.hpp>

#include "QueryEngine/ResultSet.h"
#include "QueryRenderer/Data/QueryPolyDataTable.h"
#include "QueryRenderer/Data/Types.h"
#include "QueryRenderer/Interop/QueryBuffer.h"
#include "QueryRenderer/PerGpuData.h"

namespace QueryRenderer {

class GlobalRenderContext;

class SqlPolyQueryCacheMap {
 public:
  SqlPolyQueryCacheMap(GlobalRenderContext& globalContext, const size_t maxCacheBytes);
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
    poly_caches_.clear();
    poly_table_map_.clear();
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
    SqlQueryPolyDataTableCacheShPtr sql_poly_data_table_ptr;
    size_t total_used_bytes;
    std::chrono::milliseconds last_used_time;

    PolySqlCache(const SqlQueryPolyDataTableCacheShPtr& sqlPolyDataTablePtr)
        : sql_poly_data_table_ptr(sqlPolyDataTablePtr), total_used_bytes(0) {
      last_used_time = getCurrentTimeMS();
    }

    std::string getSqlQueryStr() const {
      return sql_poly_data_table_ptr->getSqlQueryStrRef();
    }
  };

  struct ChangeLastUsedTime {
    ChangeLastUsedTime() : new_time(getCurrentTimeMS()) {}
    void operator()(PolySqlCache& cache) { cache.last_used_time = new_time; }

   private:
    std::chrono::milliseconds new_time;
  };

  struct ChangeTotalUsedBytes {
    ChangeTotalUsedBytes(size_t byteDiff) : byte_diff_(byteDiff) {}
    void operator()(PolySqlCache& cache) { cache.total_used_bytes += byte_diff_; }

   private:
    int64_t byte_diff_;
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
                                           &PolySqlCache::sql_poly_data_table_ptr>>,

          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<CacheSqlTag>,
              ::boost::multi_index::const_mem_fun<PolySqlCache,
                                                  std::string,
                                                  &PolySqlCache::getSqlQueryStr>>,

          ::boost::multi_index::ordered_non_unique<
              ::boost::multi_index::tag<CacheLastUsedTimeTag>,
              ::boost::multi_index::member<PolySqlCache,
                                           std::chrono::milliseconds,
                                           &PolySqlCache::last_used_time>>>>;

  using SqlCache_by_ptr = PolySqlCacheMap::index<CachePtrTag>::type;
  using SqlCache_by_sql = PolySqlCacheMap::index<CacheSqlTag>::type;
  using SqlCache_by_lastTime = PolySqlCacheMap::index<CacheLastUsedTimeTag>::type;

  class PerGpuData;

  struct PolyVertCache {
    QueryVertexBufferShPtr vbo;
    QueryIndexBufferShPtr ibo;
    PolySqlCacheMap sql_cache_map;
    PerGpuData* per_gpu_data;
    std::string poly_table_name;
    size_t total_used_bytes;
    bool is_overflow;
    FirstVertPerRow first_vert_per_row;

    explicit PolyVertCache(PerGpuData* perGpuDataPtr,
                           const std::string& polyTableName,
                           const bool isOverflow)
        : per_gpu_data(perGpuDataPtr)
        , poly_table_name(polyTableName)
        , total_used_bytes(0)
        , is_overflow(isOverflow) {}

    std::chrono::milliseconds getLastUpdateTime() const {
      if (sql_cache_map.size()) {
        auto& sql_lookup = sql_cache_map.get<CacheLastUsedTimeTag>();
        return sql_lookup.rbegin()->last_used_time;
      }
      return std::chrono::milliseconds(0);
    }

    void setFirstVertPerRow(FirstVertPerRow&& firstVertPerRowMoved) {
      // copy first vert per row info (which must be passed in)
      // use std::move for an in-place "copy" to avoid double memory
      // the source array will be emptied
      first_vert_per_row = std::move(firstVertPerRowMoved);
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
                  member<PolyVertCache, std::string, &PolyVertCache::poly_table_name>>,
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<CachePolyPtrTag>,
              ::boost::multi_index::identity<std::shared_ptr<PolyVertCache>>>>>;

  using PolyCache_by_tablename = PolyCacheMap::index<CachePolyTag>::type;
  using PolyCache_by_ptr = PolyCacheMap::index<CachePolyPtrTag>::type;

  class PerGpuData : public BasePerGpuData {
   public:
    PolyCacheMap poly_cache_map;
    PolyCacheMap overflow_poly_map;
    size_t total_cached_used_bytes;
    size_t total_used_bytes;

    explicit PerGpuData(RootPerGpuData& rootData)
        : BasePerGpuData(rootData), total_cached_used_bytes(0), total_used_bytes(0) {}

    ~PerGpuData() override {
      // need to make active to properly delete gpu resources
      // TODO(croot): reset to previously active renderer?
      GfxDriver::DeviceContext::ContextGuard ctx_guard(&getDeviceContext(), false);
    }
  };

  using PerGpuDataMap = std::map<GpuId, PerGpuData>;

  PerGpuDataMap poly_caches_;
  PolyCacheMap poly_table_map_;

  GlobalRenderContext& global_context_;
  const size_t max_cache_bytes_;

  static const std::chrono::milliseconds max_resource_idle_time_;
  static size_t inactivatePolyDataTableCaches(
      SqlPolyQueryCacheMap::PerGpuData& gpuData,
      BaseQueryPolyDataTable::PerGpuData& cacheBuffers,
      const bool deleteResource,
      const QueryVertexBuffer* polyTableVbo);

  static size_t inactivatePolyDataTable(SqlPolyQueryCacheMap::PerGpuData& gpuData,
                                        SqlQueryPolyDataTableCache& sqlPolyDataTablePtr,
                                        const bool deleteResource,
                                        const QueryVertexBuffer* polyTableVbo);

  static size_t inactivatePolyVertCache(SqlPolyQueryCacheMap::PerGpuData& gpuData,
                                        PolyVertCache& polyVertCache,
                                        const bool deleteResource);

  static bool cleanOldCachesToMakeRoom(SqlPolyQueryCacheMap::PerGpuData& gpuData,
                                       PolyCacheMap& polyTableMap,
                                       const size_t maxNumBytes,
                                       const std::chrono::milliseconds& cutoffTime,
                                       const std::string* polyTableNameToKeep = nullptr,
                                       const bool force = false);

  static void clearOverflowBuffers(SqlPolyQueryCacheMap::PerGpuData& gpuData,
                                   PolyCacheMap& polyTableMap);

  static std::tuple<bool, PolyCacheMap::iterator, SqlCache_by_sql::iterator> getSqlItr(
      const PolyCacheMap& polyMap,
      const std::string& polyTableName,
      const std::string& queryStr);

  static std::tuple<bool, PolyCacheMap::iterator, SqlCache_by_sql::iterator> getSqlItr(
      const SqlPolyQueryCacheMap::PerGpuData* gpuData,
      const std::string& polyTableName,
      const std::string& queryStr);
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_CACHE_POLYCACHE_H_
