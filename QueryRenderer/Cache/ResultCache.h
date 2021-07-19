#pragma once

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/ordered_index.hpp>
#include <boost/multi_index_container.hpp>

#include "QueryRenderer/Cache/HitTestCacheResults.h"
#include "QueryRenderer/Interface/RenderQueryInterfaceDeclarations.h"
#include "QueryRenderer/Interface/ResultCacheTypes.h"
#include "QueryRenderer/Interface/SqlSelectedTableInfo.h"
#include "QueryRenderer/Types.h"
#include "QueryRenderer/Utils/TimeUtils.h"

namespace QueryRenderer {

struct RowIdHitTestOffsetData;

struct QueryResultCacheItem {
  ResultCacheId cache_id;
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
                          // RenderHandler::get_result_row_for_pixel
  std::chrono::milliseconds last_used_time;

  explicit QueryResultCacheItem(
      const ResultCacheId cache_id,
      const std::string& sql_str,
      const size_t num_bytes,
      const std::shared_ptr<ResultSet>& results,
      TargetEntries&& in_result_targets,
      const std::shared_ptr<SQLSelectedTableContainer>& used_tables_in_query,
      const bool could_run_in_situ);

  bool hasResults() const;
  bool isProjectionQuery() const { return !hasResults() || could_run_insitu; }
};

class QueryResultCache {
 public:
  static constexpr ResultCacheId kEmptyCacheId = 0u;

  QueryResultCache() : total_cached_bytes_{0u}, next_cache_id_{kEmptyCacheId + 1} {}

  QueryResultCacheItemShPtr addQueryResultToCache(
      const std::string& sql_str,
      const std::shared_ptr<ResultSet>& results,
      TargetEntries&& result_row_shape,
      const std::shared_ptr<SQLSelectedTableContainer>& used_tables_in_query,
      const bool could_run_in_situ);

  QueryResultCacheItemShPtr updateQueryResultsInCache(
      const std::string& sql_str,
      const std::shared_ptr<ResultSet>& results,
      TargetEntries&& result_row_shape,
      const std::shared_ptr<SQLSelectedTableContainer>& used_tables_in_query);

  void removeQueryResultsFromCache(const QueryResultCacheItemShPtr& item);
  void clear();

  bool hasQueryCache(const std::string& sql_str);

  HitTestCacheResults getQueryCacheResults(
      const Catalog_Namespace::Catalog& cat,
      const ResultCacheId cache_id,
      const int64_t rowid_to_unpack/*,
      const ResultSet::GeoReturnType geoReturnType*/) const;

 private:
  static const std::chrono::milliseconds max_cache_idle_time_;

  size_t total_cached_bytes_;

  struct ResultCacheIdTag {};
  struct SqlStrTag {};
  struct QueryResultItemPtrTag {};

  struct UpdateCacheResults {
    UpdateCacheResults(const std::shared_ptr<ResultSet>& results,
                       TargetEntries&& result_targets,
                       std::shared_ptr<SQLSelectedTableContainer> used_tables_in_query,
                       const size_t num_bytes,
                       bool update_time = true);

    void operator()(QueryResultCacheItemShPtr& render_cache);

   private:
    std::chrono::milliseconds new_time_;
    std::shared_ptr<ResultSet> new_results_;
    TargetEntries new_result_targets_;
    std::shared_ptr<SQLSelectedTableContainer> new_used_tables_in_query_;
    size_t new_size_;
    bool update_time_;
  };

  struct UpdateCacheGeoReturnType;

  using QueryResultMap = ::boost::multi_index_container<
      QueryResultCacheItemShPtr,
      ::boost::multi_index::indexed_by<
          ::boost::multi_index::ordered_unique<
              ::boost::multi_index::tag<ResultCacheIdTag>,
              ::boost::multi_index::member<QueryResultCacheItem,
                                           ResultCacheId,
                                           &QueryResultCacheItem::cache_id>>,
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
  std::vector<uint32_t> cache_id_free_list_;
  uint32_t next_cache_id_;

  ResultCacheId getNextUnusedCacheId();
  void purgeUnusedCaches();
};

}  // namespace QueryRenderer
