#ifndef QUERYRENDERER_CACHE_RESULTCACHE_H_
#define QUERYRENDERER_CACHE_RESULTCACHE_H_

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/ordered_index.hpp>
#include <boost/multi_index_container.hpp>

#include "QueryRenderer/Cache/HitTestCacheResults.h"
#include "QueryRenderer/Interface/RenderQueryInterfaceDeclarations.h"
#include "QueryRenderer/Interface/SqlSelectedTableInfo.h"
#include "QueryRenderer/Types.h"
#include "QueryRenderer/Utils/TimeUtils.h"

namespace QueryRenderer {

struct RowIdHitTestOffsetData;

struct QueryResultCacheItem {
  TableId table_id;
  std::string sql_str;
  size_t cached_bytes;
  std::shared_ptr<ResultSet> results;
  TargetEntries result_targets;
  std::shared_ptr<SQLSelectedTableContainer> used_tables_in_query;
  std::unique_ptr<RowIdHitTestOffsetData> row_id_offset_data;
  bool could_run_insitu;  // true if the query could be run in-situ, this can be used to
                          // determine, along with the size of used_tables_in_query, as a
                          // reasonable way to determine if the query was a projection
                          // query, which is used during hit-testing:
                          // MapDRenderHandler::get_result_row_for_pixel
  std::chrono::milliseconds last_used_time;

  explicit QueryResultCacheItem(
      const TableId tableId,
      const std::string& sqlStr,
      const size_t numBytes,
      const std::shared_ptr<ResultSet>& results,
      TargetEntries&& inResultTargets,
      const std::shared_ptr<SQLSelectedTableContainer>& usedTablesInQuery,
      const bool couldRunInSitu);

  bool hasResults() const;
  bool isProjectionQuery() const { return !hasResults() || could_run_insitu; }
};

class QueryResultCache {
 public:
  static const TableId empty_table_id;

  QueryResultCache() : total_cached_bytes_(0) {}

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

  void removeQueryResultsFromCache(const QueryResultCacheItemShPtr& itemPtr);
  void clear();

  bool hasQueryCache(const std::string& sqlStr);

  HitTestCacheResults getQueryCacheResults(
      const Catalog_Namespace::Catalog& cat,
      const TableId tableId,
      const int64_t rowidToUnpack/*,
      const ResultSet::GeoReturnType geoReturnType*/) const;

 private:
  static const std::chrono::milliseconds max_cache_idle_time_;

  size_t total_cached_bytes_;

  struct TableIdTag {};
  struct SqlStrTag {};
  struct QueryResultItemPtrTag {};

  struct UpdateCacheResults {
    UpdateCacheResults(const std::shared_ptr<ResultSet>& results,
                       TargetEntries&& resultTargets,
                       const size_t numBytes,
                       bool updateTime = true);

    void operator()(QueryResultCacheItemShPtr& renderCache);

   private:
    std::chrono::milliseconds new_time_;
    std::shared_ptr<ResultSet> new_results_;
    TargetEntries new_result_targets_;
    size_t new_size_;
    bool update_time_;
  };

  struct UpdateCacheGeoReturnType;

  using QueryResultMap = ::boost::multi_index_container<
      QueryResultCacheItemShPtr,
      ::boost::multi_index::indexed_by<
          ::boost::multi_index::ordered_unique<
              ::boost::multi_index::tag<TableIdTag>,
              ::boost::multi_index::
                  member<QueryResultCacheItem, TableId, &QueryResultCacheItem::table_id>>,
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<SqlStrTag>,
              ::boost::multi_index::member<QueryResultCacheItem,
                                           decltype(QueryResultCacheItem::sql_str),
                                           &QueryResultCacheItem::sql_str>>,
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<QueryResultItemPtrTag>,
              ::boost::multi_index::identity<QueryResultCacheItemShPtr>>>>;

  using QueryResultMap_by_SqlStr = QueryResultMap::index<SqlStrTag>::type;
  using QueryResultMap_by_Pointer = QueryResultMap::index<QueryResultItemPtrTag>::type;

  mutable QueryResultMap query_result_map_;

  TableId getNextUnusedTableId();
  void purgeUnusedCaches();
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_CACHE_RESULTCACHE_H_
