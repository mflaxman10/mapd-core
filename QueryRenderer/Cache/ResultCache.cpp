#include "QueryRenderer/Cache/ResultCache.h"

#include "Catalog/Catalog.h"
#include "QueryEngine/ResultSet.h"
#include "QueryRenderer/Cache/RowIdHitTestOffsetData.h"
#include "QueryRenderer/Data/QueryDataTable.h"

namespace QueryRenderer {

namespace {
inline size_t numBytesFromResults(const std::shared_ptr<ResultSet>& results) {
  if (!results || results->definitelyHasNoRows()) {
    return 0;
  }
  if (!results->getStorage()) {
    // valid results but with no storage
    // this only happens for in-situ polys
    // must compute estimated size some other way
    // @TODO simon.eves
    // HOW TO ESTIMATE THE SIZE WITH NO ResultRows?
    return 0;
  }
  return results->getQueryMemDesc().getBufferSizeBytes(results->getDeviceType());
}
}  // namespace

const TableId QueryResultCache::empty_table_id = 0;

QueryResultCacheItem::QueryResultCacheItem(
    const TableId table_id,
    const std::string& sql_str,
    const size_t num_bytes,
    const std::shared_ptr<ResultSet>& results,
    TargetEntries&& in_result_targets,
    const std::shared_ptr<SQLSelectedTableContainer>& used_tables_in_query,
    const bool could_run_in_situ)
    : table_id{table_id}
    , sql_str{sql_str}
    , cached_bytes{num_bytes}
    , results{results}
    , result_targets{in_result_targets}
    , used_tables_in_query{used_tables_in_query}
    , could_run_insitu{could_run_in_situ}
    , last_used_time{getCurrentTimeMS()} {
  if (!hasResults()) {  // no results, so build the offset data
    row_id_offset_data = std::make_unique<RowIdHitTestOffsetData>(
        sql_str, used_tables_in_query->phys_tables, result_targets);
  }
}

bool QueryResultCacheItem::hasResults() const {
  return results && !results->isExplain();
}

struct QueryResultCache::UpdateCacheGeoReturnType {
  UpdateCacheGeoReturnType(const ResultSet::GeoReturnType geo_return_type)
      : geo_return_type_(geo_return_type) {}
  void operator()(QueryResultCacheItemShPtr& render_cache);

 private:
  ResultSet::GeoReturnType geo_return_type_;
};

QueryResultCache::UpdateCacheResults::UpdateCacheResults(
    const std::shared_ptr<ResultSet>& results,
    TargetEntries&& result_targets,
    std::shared_ptr<SQLSelectedTableContainer> used_tables_in_query,
    const size_t num_bytes,
    bool update_time)
    : new_results_(results)
    , new_result_targets_(std::move(result_targets))
    , new_used_tables_in_query_(std::move(used_tables_in_query))
    , new_size_(num_bytes)
    , update_time_(update_time) {
  new_time_ = getCurrentTimeMS();
}

void QueryResultCache::UpdateCacheResults::operator()(
    QueryResultCacheItemShPtr& render_cache) {
  if (update_time_) {
    render_cache->last_used_time = new_time_;
  }
  render_cache->results = std::move(new_results_);
  render_cache->result_targets = std::move(new_result_targets_);
  render_cache->used_tables_in_query = std::move(new_used_tables_in_query_);
  render_cache->cached_bytes = new_size_;
  CHECK(render_cache->used_tables_in_query);
  // the new result targets above require an update of the rowid offsets to ensure
  // pointers are in-sync

  if (!render_cache->hasResults()) {
    CHECK(render_cache->used_tables_in_query);
    render_cache->row_id_offset_data = std::make_unique<RowIdHitTestOffsetData>(
        render_cache->sql_str,
        render_cache->used_tables_in_query->phys_tables,
        render_cache->result_targets);
  } else {
    render_cache->row_id_offset_data = nullptr;
  }
}

void QueryResultCache::UpdateCacheGeoReturnType::operator()(
    QueryResultCacheItemShPtr& render_cache) {
  if (render_cache->results &&
      render_cache->results->getGeoReturnType() != geo_return_type_) {
    render_cache->results->setGeoReturnType(geo_return_type_);
  }
}

TableId QueryResultCache::getNextUnusedTableId() {
  uint32_t id{0u};
  if (table_id_free_list_.size()) {
    id = table_id_free_list_.back();
    table_id_free_list_.pop_back();
  } else {
    id = next_table_id_++;
  }
  return id;
}

void QueryResultCache::purgeUnusedCaches() {
  size_t cnt = 0;
  size_t removed_bytes = 0;
  auto itr = query_result_map_.begin();
  for (; itr != query_result_map_.end();) {
    if (itr->use_count() == 1) {
      // no one else is referencing the cache, so it can be removed
      cnt++;
      VLOG(1) << "QueryResultCache: purging results for query \"" << (*itr)->sql_str
              << "\". Cache id: " << (*itr)->table_id << ". Freeing up "
              << (*itr)->cached_bytes
              << " bytes. Remaining use_count: " << (*itr)->results.use_count();
      removed_bytes += (*itr)->cached_bytes;
      table_id_free_list_.push_back((*itr)->table_id);
      itr = query_result_map_.erase(itr);
    } else {
      itr++;
    }
  }

  total_cached_bytes_ -= removed_bytes;
}

QueryResultCacheItemShPtr QueryResultCache::addQueryResultToCache(
    const std::string& sql_str,
    const std::shared_ptr<ResultSet>& results,
    TargetEntries&& result_targets,
    const std::shared_ptr<SQLSelectedTableContainer>& used_tables_in_query,
    const bool could_run_in_situ) {
  // TODO(croot): make thread safe?

  purgeUnusedCaches();

  auto num_bytes = numBytesFromResults(results);
  auto& cache_map_by_sql = query_result_map_.get<SqlStrTag>();
  auto itr = cache_map_by_sql.find(sql_str);
  RUNTIME_EX_ASSERT(itr == cache_map_by_sql.end(),
                    "The sql \"" + sql_str +
                        "\" already exists in the cache. If there are new results, call "
                        "updateQueryResultsInCache()");

  auto table_id = getNextUnusedTableId();
  CHECK(query_result_map_.find(table_id) == query_result_map_.end())
      << " table_id=" << table_id;

  auto rtnpair = query_result_map_.emplace(
      std::make_shared<QueryResultCacheItem>(table_id,
                                             sql_str,
                                             num_bytes,
                                             results,
                                             std::move(result_targets),
                                             used_tables_in_query,
                                             could_run_in_situ));

  CHECK(rtnpair.second);
  total_cached_bytes_ += num_bytes;

  VLOG(1) << "Caching query \"" << sql_str
          << "\" for hit testing with id: " << (*rtnpair.first)->table_id
          << ". Num bytes in cache: " << num_bytes
          << ". Total used bytes in cache: " << total_cached_bytes_;

  return *(rtnpair.first);
}

QueryResultCacheItemShPtr QueryResultCache::updateQueryResultsInCache(
    const std::string& sql_str,
    const std::shared_ptr<ResultSet>& results,
    TargetEntries&& result_targets,
    const std::shared_ptr<SQLSelectedTableContainer>& used_tables_in_query) {
  // TODO(croot): make thread safe?
  purgeUnusedCaches();
  auto& cache_map_by_sql = query_result_map_.get<SqlStrTag>();
  auto itr = cache_map_by_sql.find(sql_str);

  RUNTIME_EX_ASSERT(
      itr != cache_map_by_sql.end(),
      "A render query result cache for sql \"" + sql_str + "\" does not exist.");

  auto num_bytes = numBytesFromResults(results);
  auto curr_bytes = (*itr)->cached_bytes;

  cache_map_by_sql.modify(
      itr,
      UpdateCacheResults(
          results, std::move(result_targets), used_tables_in_query, num_bytes));
  total_cached_bytes_ += (num_bytes - curr_bytes);
  return *itr;
}

void QueryResultCache::removeQueryResultsFromCache(
    const QueryResultCacheItemShPtr& item) {
  // TODO(croot): make thread safe?
  purgeUnusedCaches();
  auto& cache_map_by_ptr = query_result_map_.get<QueryResultItemPtrTag>();
  auto itr = cache_map_by_ptr.find(item);

  RUNTIME_EX_ASSERT(
      itr != cache_map_by_ptr.end(),
      "A render query result cache for sql \"" + item->sql_str + "\" does not exist.");

  const auto bytes = (*itr)->cached_bytes;
  if (itr->use_count() <= 2) {
    VLOG(1) << "QueryResultCache: removing results for query \"" << (*itr)->sql_str
            << "\". Cache id: " << (*itr)->table_id << ". Freeing up "
            << (*itr)->cached_bytes
            << " bytes. Remaining use_count: " << (*itr)->results.use_count();
    table_id_free_list_.push_back((*itr)->table_id);
    cache_map_by_ptr.erase(itr);
    total_cached_bytes_ -= bytes;
  } else {
    VLOG(1) << "Did not remove results for query \"" << item->sql_str
            << "\" from hit-test cache as it's being referenced by others. Remaining use "
               "count: "
            << (itr->use_count() - 1)
            << " results use count: " << (*itr)->results.use_count()
            << ", cache id: " << (*itr)->table_id << ", cached bytes: " << bytes << ".";
  }
}

void QueryResultCache::clear() {
  query_result_map_.clear();
  table_id_free_list_.clear();
  next_table_id_ = 1u;
  total_cached_bytes_ = 0;
}

bool QueryResultCache::hasQueryCache(const std::string& sql_str) {
  purgeUnusedCaches();
  auto& cache_map_by_sql = query_result_map_.get<SqlStrTag>();
  return cache_map_by_sql.find(sql_str) != cache_map_by_sql.end();
}

HitTestCacheResults QueryResultCache::getQueryCacheResults(
    const Catalog_Namespace::Catalog& catalog,
    const TableId table_id,
    const int64_t rowid_to_unpack/*,
    const ResultSet::GeoReturnType geo_return_type*/) const {
  auto itr = query_result_map_.find(table_id);
  RUNTIME_EX_ASSERT(itr != query_result_map_.end(),
                    "A render query result cache for table id " +
                        std::to_string(table_id) + " does not exist.");
  query_result_map_.modify(
      itr,
      UpdateCacheGeoReturnType(/*geo_return_type*/ ResultSet::GeoReturnType::WktString));

  const auto& cache_item = *(*itr);
  const auto& rowid_offset_data = cache_item.row_id_offset_data;

  CHECK(cache_item.used_tables_in_query);
  auto& used_tables = *cache_item.used_tables_in_query;

  HitTestTableContainer hittest_table_info;
  if (rowid_offset_data) {
    hittest_table_info =
        rowid_offset_data->unpackRowId(rowid_to_unpack, used_tables.phys_tables);
  } else {
    if (cache_item.isProjectionQuery()) {
      // If a query is cached as a non-projection query, but it could run in-situ (i.e.
      // forced non-insitu for some reason, usually this means legacy poly rendering using
      // chunkitr interface), we can still utilize multiple rowids for backwards lookups,
      // so make sure to include all the table info for this rowid. NOTE: rowid here is
      // the index into a result set, and that result set could have multiple rowids
      std::transform(used_tables.phys_tables.begin(),
                     used_tables.phys_tables.end(),
                     std::back_inserter(hittest_table_info),
                     [rowid_to_unpack](const auto& used_table) {
                       return HitTestTableInfo{
                           used_table,
                           {{DataTable::kDefaultIdColumnName, rowid_to_unpack}}};
                     });
    } else {
      hittest_table_info.push_back(
          {*used_tables.phys_tables.begin(),
           {{DataTable::kDefaultIdColumnName, rowid_to_unpack}}});
    }
  }

  // Add all view tables to the hit-test cache results if any tables the view references
  // currently exist in the hit-test results
  for (auto& view : used_tables.views) {
    HitTestTableInfo view_info{view, {}};
    auto& hittest_table_by_name = hittest_table_info.get<HitTestTableInfo::NameTag>();
    const auto& sel_tables = view.target_table_names;

    for (const auto& table : sel_tables) {
      auto itr = hittest_table_by_name.find(table);
      if (itr != hittest_table_by_name.end()) {
        auto& hittest_table_info = *itr;  // struct HitTestTableInfo
        CHECK_EQ(hittest_table_info.col_rowid_map.size(), 1u);
        auto rowid_item = hittest_table_info.col_rowid_map.begin();
        const auto& rowid_col_name = rowid_item->first;
        auto cd =
            catalog.getMetadataForColumn(hittest_table_info.getTableId(), rowid_col_name);
        CHECK(cd) << hittest_table_info.getTableNameRef() << ":" << rowid_col_name;

        // gets the column name from the view if it directly aliases the table/column for
        // a rowid column
        auto column_name =
            view.getAliasedColumn(hittest_table_info.getTableId(), cd->columnId);
        if (column_name) {
          view_info.col_rowid_map[*column_name] = rowid_item->second;
        }
      }
    }

    if (view_info.col_rowid_map.size()) {
      hittest_table_info.push_back(view_info);
    }
  }

  return {cache_item.sql_str,
          cache_item.results.get(),
          cache_item.result_targets,
          hittest_table_info,
          cache_item.isProjectionQuery()};
}

}  // namespace QueryRenderer
