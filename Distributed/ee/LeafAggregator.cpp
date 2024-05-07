/*
 * Copyright 2022 HEAVY.AI, Inc.
 */

#include "LeafAggregator.h"

#include <boost/range/adaptor/reversed.hpp>
#include <future>

#include "Catalog/Catalog.h"
#include "Logger/Logger.h"
#include "QueryEngine/Descriptors/RelAlgExecutionDescriptor.h"
#include "QueryEngine/ErrorHandling.h"
#include "QueryEngine/RelAlgDagSerializer/Serializer.h"
#include "QueryEngine/RelAlgExecutor.h"
#include "QueryEngine/ResultSet.h"
#include "QueryEngine/ThriftSerializers.h"
#include "QueryRenderer/Interface/RenderSessionKey.h"
#include "Shared/Compressor.h"
#include "Shared/misc.h"
#include "Shared/scope.h"
#include "ThriftHandler/DBHandler.h"

#ifdef HAVE_RENDERING
#include "QueryRenderer/AggregationContext.h"
#include "QueryRenderer/Data/Transforms/Enums.h"
#include "QueryRenderer/Interface/RenderRequestInfo.h"
#include "QueryRenderer/QueryRenderManager.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Renderer.h"
#include "QueryRenderer/ThriftUtils.h"
#endif  // HAVE_RENDERING

using apache::thrift::TException;
using TDictionaryGenerations = std::vector<TDictionaryGeneration>;

#define INVALID_SESSION_ID ""

namespace {
void update_foreign_table_dictionary_generations(
    int32_t table_id,
    int32_t col_id,
    const Catalog_Namespace::Catalog& cat,
    TDictionaryGenerations& string_dictionary_generations) {
  if (!dynamic_cast<const foreign_storage::ForeignTable*>(
          cat.getMetadataForTable(table_id, false))) {
    // Only reset generations for foreign tables.
    return;
  }

  auto cd = cat.getMetadataForColumn(table_id, col_id);
  CHECK(cd);
  const auto& col_ti =
      cd->columnType.is_array() ? cd->columnType.get_elem_type() : cd->columnType;
  if ((col_ti.is_string() && col_ti.get_compression() == kENCODING_DICT)) {
    const auto dict_id = col_ti.get_comp_param();
    const auto dd = cat.getMetadataForDict(dict_id);
    CHECK(dd && dd->stringDict);
    // Reset the generation to the current entry count, now that all foreign tables have
    // populated their dictionaries for the query.
    for (auto& dict_gen : string_dictionary_generations) {
      if (dict_gen.dict_id == dict_id) {
        dict_gen.entry_count = dd->stringDict->storageEntryCount();
      }
    }
  }
}
}  // namespace

LeafAggregator::LeafAggregator(const std::vector<LeafHostInfo>& leaves) {
  // TODO(Misiu): Merge this init statment into the for loop once we have c++20 support.
  int32_t num_leaves = leaves.size();
  int32_t leaf_id = 0;
  for (const auto& leaf : leaves) {
    leaves_.emplace_back(new PersistentLeafClient(leaf, true, leaf_id++, num_leaves));
  }
  leaf_id = 0;
  for (const auto& leaf : leaves) {
    leaves_no_timeout_.emplace_back(
        new PersistentLeafClient(leaf, false, leaf_id++, num_leaves));
  }
  executor_locked_ = false;
}

bool LeafAggregator::queryShouldRunOnLeaves(
    const ParserWrapper& pw,
    const std::string& query_str,
    const Catalog_Namespace::SessionInfo& session_info) {
  if (pw.is_itas) {
    return true;
  }
  if (pw.is_ctas) {
    return true;
  }
  std::unique_ptr<Parser::Stmt> stmt =
      Parser::create_stmt_for_query(query_str, session_info);

  if (auto grant_stmt = dynamic_cast<Parser::GrantPrivilegesStmt*>(stmt.get())) {
    if (grant_stmt->get_object_type() == "DASHBOARD") {
      return false;
    }
  }
  if (auto revoke_stmt = dynamic_cast<Parser::RevokePrivilegesStmt*>(stmt.get())) {
    if (revoke_stmt->get_object_type() == "DASHBOARD") {
      return false;
    }
  }
  return true;
}

namespace {

std::vector<const TableDescriptor*> get_dag_inputs(const RelAlgNode* ra,
                                                   const RelAlgNode* prev) {
  CHECK(ra);
  if (ra == prev) {
    return {};
  }
  const auto scan_ra = dynamic_cast<const RelScan*>(ra);
  if (scan_ra) {
    return {scan_ra->getTableDescriptor()};
  }
  std::vector<const TableDescriptor*> result;
  // only descend to the previous RA node
  for (size_t i = 0; i < ra->inputCount(); ++i) {
    const auto in_ra = ra->getInput(i);
    const auto in_ra_inputs = get_dag_inputs(in_ra, prev);
    result.insert(result.end(), in_ra_inputs.begin(), in_ra_inputs.end());
  }
  return result;
}

bool input_is_replicated(const RelAlgNode* ra, const RelAlgNode* prev) {
  CHECK(ra);
  if (dynamic_cast<const RelLogicalValues*>(ra)) {
    return false;
  }
  const auto inputs = get_dag_inputs(ra, prev);
  // only RA nodes with inputs should be executed on the leaf nodes, so we should always
  // have inputs here
  CHECK(!inputs.empty());
  return table_is_replicated(inputs.front());
}

using TTableGenerations = std::vector<TTableGeneration>;

const TTableGeneration& find_table_generation(const TTableGenerations& table_generations,
                                              const int table_id,
                                              int32_t db_id) {
  const auto it =
      std::find_if(table_generations.begin(),
                   table_generations.end(),
                   [table_id, db_id](const TTableGeneration& needle) {
                     return table_id == needle.table_id && db_id == needle.db_id;
                   });
  if (it == table_generations.end()) {
    throw std::runtime_error("Unable to find table id " + std::to_string(table_id) +
                             ". Possible catalog inconsistency.");
  }
  return *it;
}

using TColumnRanges = std::vector<TColumnRange>;

const TColumnRange& find_column_range(const TColumnRanges& column_ranges,
                                      int32_t col_id,
                                      int32_t table_id,
                                      int32_t db_id) {
  const auto it = std::find_if(column_ranges.begin(),
                               column_ranges.end(),
                               [col_id, table_id, db_id](const TColumnRange& r) {
                                 return r.col_id == col_id && r.table_id == table_id &&
                                        r.db_id == db_id;
                               });
  CHECK(it != column_ranges.end());
  return *it;
}

TColumnRanges aggregate_two_leaf_ranges(
    const TColumnRanges& acc_ranges,
    const size_t leaf_idx,
    const std::vector<TPendingQuery>& pending_queries) {
  CHECK_GT(leaf_idx, 0u);
  CHECK_LT(leaf_idx, pending_queries.size());
  const auto& leaf_ranges = pending_queries[leaf_idx].column_ranges;
  CHECK_EQ(acc_ranges.size(), leaf_ranges.size());
  TColumnRanges result;
  for (const auto& lhs_column_range : acc_ranges) {
    const auto it = std::find_if(leaf_ranges.begin(),
                                 leaf_ranges.end(),
                                 [&lhs_column_range](const TColumnRange& r) {
                                   return r.col_id == lhs_column_range.col_id &&
                                          r.table_id == lhs_column_range.table_id &&
                                          r.db_id == lhs_column_range.db_id;
                                 });
    CHECK(it != leaf_ranges.end());
    const auto& rhs_column_range = *it;
    CHECK_EQ(lhs_column_range.type, rhs_column_range.type);
    const auto cat =
        Catalog_Namespace::SysCatalog::instance().getCatalog(lhs_column_range.db_id);
    CHECK(cat);
    const auto td = cat->getMetadataForTable(lhs_column_range.table_id);
    CHECK(td);
    if (table_is_replicated(td)) {
      result.push_back(find_column_range(pending_queries[0].column_ranges,
                                         lhs_column_range.col_id,
                                         lhs_column_range.table_id,
                                         lhs_column_range.db_id));
      continue;
    }
    TColumnRange column_range;
    column_range.type = lhs_column_range.type;
    column_range.col_id = lhs_column_range.col_id;
    column_range.table_id = lhs_column_range.table_id;
    column_range.db_id = lhs_column_range.db_id;
    switch (column_range.type) {
      case TExpressionRangeType::INTEGER: {
        // handle empty lhs range
        if (lhs_column_range.int_min > lhs_column_range.int_max) {
          column_range = rhs_column_range;
          break;
        }
        // handle empty rhs range
        if (rhs_column_range.int_min > rhs_column_range.int_max) {
          column_range = lhs_column_range;
          break;
        }
        CHECK_EQ(lhs_column_range.bucket, rhs_column_range.bucket);
        column_range.bucket = lhs_column_range.bucket;
        int64_t start_rowid{0};
        const auto cd =
            cat->getMetadataForColumn(column_range.table_id, column_range.col_id);
        CHECK(cd);
        if (cd && cd->isVirtualCol) {
          CHECK(cd->columnName == "rowid");
          CHECK_EQ(kBIGINT, cd->columnType.get_type());
          const auto& table_generation =
              find_table_generation(pending_queries[leaf_idx].table_generations,
                                    column_range.table_id,
                                    column_range.db_id);
          const auto& acc_table_generation =
              find_table_generation(pending_queries[0].table_generations,
                                    column_range.table_id,
                                    column_range.db_id);
          // The first leaf rowid's always start from 0, makes this range aggregation
          // logic easier.
          CHECK_EQ(0, acc_table_generation.start_rowid);
          start_rowid = table_generation.start_rowid;
        }
        column_range.int_min =
            std::min(lhs_column_range.int_min, rhs_column_range.int_min + start_rowid);
        column_range.int_max =
            std::max(lhs_column_range.int_max, rhs_column_range.int_max + start_rowid);
        break;
      }
      case TExpressionRangeType::FLOAT:
      case TExpressionRangeType::DOUBLE:
        // handle empty lhs range
        if (lhs_column_range.fp_min > lhs_column_range.fp_max) {
          column_range = rhs_column_range;
          break;
        }
        // handle empty rhs range
        if (rhs_column_range.fp_min > rhs_column_range.fp_max) {
          column_range = lhs_column_range;
          break;
        }
        column_range.fp_min = std::min(lhs_column_range.fp_min, rhs_column_range.fp_min);
        column_range.fp_max = std::max(lhs_column_range.fp_max, rhs_column_range.fp_max);
        break;
      case TExpressionRangeType::INVALID:
        break;
      default:
        CHECK(false);
    }

    column_range.has_nulls = lhs_column_range.has_nulls || rhs_column_range.has_nulls;
    result.push_back(column_range);
  }
  return result;
}

TColumnRanges aggregate_leaf_ranges(const std::vector<TPendingQuery>& pending_queries) {
  CHECK(!pending_queries.empty());
  auto aggregated_ranges = pending_queries.front().column_ranges;
  for (size_t i = 1; i < pending_queries.size(); ++i) {
    aggregated_ranges = aggregate_two_leaf_ranges(aggregated_ranges, i, pending_queries);
  }
  return aggregated_ranges;
}

TDictionaryGenerations aggregate_two_leaf_dictionary_generations(
    const TDictionaryGenerations& lhs,
    const TDictionaryGenerations& rhs) {
  CHECK_EQ(lhs.size(), rhs.size());
  TDictionaryGenerations result;
  for (const auto& lhs_dictionary_generation : lhs) {
    const auto it =
        std::find_if(rhs.begin(),
                     rhs.end(),
                     [&lhs_dictionary_generation](const TDictionaryGeneration& r) {
                       return r.dict_id == lhs_dictionary_generation.dict_id &&
                              r.db_id == lhs_dictionary_generation.db_id;
                     });
    if (it == rhs.end()) {
      throw std::runtime_error(
          "Detected string dictionary ID mismatch. Possible catalog inconsistency.");
    }
    const auto& rhs_dictionary_generation = *it;
    TDictionaryGeneration dictionary_generation;
    dictionary_generation.dict_id = lhs_dictionary_generation.dict_id;
    dictionary_generation.db_id = lhs_dictionary_generation.db_id;
    dictionary_generation.entry_count = std::min(lhs_dictionary_generation.entry_count,
                                                 rhs_dictionary_generation.entry_count);
    result.push_back(dictionary_generation);
  }
  return result;
}

TDictionaryGenerations aggregate_dictionary_generations(
    const std::vector<TPendingQuery>& pending_queries) {
  CHECK(!pending_queries.empty());
  auto dictionary_generations = pending_queries.front().dictionary_generations;
  for (size_t i = 1; i < pending_queries.size(); ++i) {
    dictionary_generations = aggregate_two_leaf_dictionary_generations(
        dictionary_generations, pending_queries[i].dictionary_generations);
  }
  return dictionary_generations;
}

TTableGenerations aggregate_two_leaf_table_generations(const TTableGenerations& lhs,
                                                       const TTableGenerations& rhs,
                                                       const int64_t start_rowid) {
  CHECK_EQ(lhs.size(), rhs.size());
  TTableGenerations result;
  for (const auto& lhs_table_generation : lhs) {
    const auto& rhs_table_generation = find_table_generation(
        rhs, lhs_table_generation.table_id, lhs_table_generation.db_id);
    const auto td = Catalog_Namespace::get_metadata_for_table(
        {lhs_table_generation.db_id, lhs_table_generation.table_id});
    CHECK(td);
    TTableGeneration table_generation;
    table_generation.table_id = lhs_table_generation.table_id;
    table_generation.db_id = lhs_table_generation.db_id;
    if (table_is_replicated(td)) {
      table_generation.tuple_count = rhs_table_generation.tuple_count;
      table_generation.start_rowid = 0;
    } else {
      table_generation.tuple_count = rhs_table_generation.tuple_count;
#ifdef HAVE_RENDERING
      table_generation.start_rowid = start_rowid;
#else
      table_generation.start_rowid =
          lhs_table_generation.start_rowid + lhs_table_generation.tuple_count;
#endif  // HAVE_RENDERING
    }
    result.push_back(table_generation);
  }
  return result;
}

void aggregate_table_generations(std::vector<TPendingQuery>& pending_queries) {
  CHECK(!pending_queries.empty());
  for (size_t i = 1; i < pending_queries.size(); ++i) {
    pending_queries[i].table_generations =
        aggregate_two_leaf_table_generations(pending_queries[i - 1].table_generations,
                                             pending_queries[i].table_generations,
                                             i * 100 * 1000 * 1000 * 1000L);
  }
}

void check_leaf_layout_consistency(
    const std::vector<std::shared_ptr<ResultSet>>& leaf_results) {
  if (leaf_results.empty()) {
    return;
  }
  const auto& leaf_result = leaf_results.front();
  const auto& ref_layout = leaf_result->getQueryMemDesc();
  CHECK(
      !(ref_layout.getQueryDescriptionType() ==
        QueryDescriptionType::TableFunction));  // Not allowed for distributed queries yet
  for (const auto& rs : leaf_results) {
    const auto& layout = rs->getQueryMemDesc();
    CHECK(ref_layout == layout);
    if (layout.getQueryDescriptionType() != QueryDescriptionType::GroupByBaselineHash &&
        layout.getQueryDescriptionType() != QueryDescriptionType::Projection) {
      CHECK_EQ(ref_layout.getEntryCount(), layout.getEntryCount());
    }
    // TODO(adb): the below check might be unnecessary since presumably the `ref_layout`
    // sets all these properties appropriately.
    CHECK(!layout.hasInterleavedBinsOnGpu());
    CHECK(!layout.sortOnGpu());
    CHECK(!layout.didOutputColumnar());
  }
}

void check_query_table_consistency(const std::vector<TPendingQuery>& pending_queries,
                                   const Catalog_Namespace::Catalog& cat,
                                   const int table_id) {
  CHECK(!pending_queries.empty());
  const auto td = cat.getMetadataForTable(table_id);
  if (!td) {
    throw std::runtime_error("Failed to find table id " + std::to_string(table_id) +
                             " on aggregator. Possible catalog inconsistency.");
  }
  const auto db_id = cat.getDatabaseId();
  const auto& ref_table_generation =
      find_table_generation(pending_queries.front().table_generations, table_id, db_id);
  for (const auto& pending_query : pending_queries) {
    const auto& crt_table_generation =
        find_table_generation(pending_query.table_generations, table_id, db_id);
    if (table_is_replicated(td)) {
      if (crt_table_generation.tuple_count != ref_table_generation.tuple_count) {
        throw std::runtime_error("Inconsistent size for replicated table " +
                                 td->tableName + " across leaves not supported yet");
      }
    }
  }
}

void check_query_tables_consistency(const std::vector<TPendingQuery>& pending_queries) {
  CHECK(!pending_queries.empty());
  const TPendingQuery& pending_query = pending_queries.front();
  for (const TTableGeneration& table_generation : pending_query.table_generations) {
    const auto cat =
        Catalog_Namespace::SysCatalog::instance().getCatalog(table_generation.db_id);
    CHECK(cat);
    check_query_table_consistency(pending_queries, *cat, table_generation.table_id);
  }
}

// Checks for inconsistently cached foreign table data among leaves and clears cached
// table data if inconsistency exists. Returns a boolean indicating whether an
// inconsistency was encountered.
bool ensure_foreign_table_cache_consistency(
    const std::vector<TPendingQuery>& pending_queries,
    const Catalog_Namespace::SessionInfo& parent_session_info,
    LeafAggregator* leaf_aggregator) {
  CHECK(!pending_queries.empty());
  std::set<std::string> inconsistent_table_names;
  std::map<shared::TableKey, bool> cache_status_map;
  const auto& catalog = parent_session_info.getCatalog();
  for (size_t i = 0; i < pending_queries.size(); i++) {
    for (const auto& cache_status : pending_queries[i].table_cache_status) {
      const shared::TableKey table_key{cache_status.db_id, cache_status.table_id};
      const auto it = cache_status_map.find(table_key);
      if (it == cache_status_map.end()) {
        CHECK_EQ(i, size_t(0));
        cache_status_map[table_key] = cache_status.is_cached_on_disk;
      } else {
        if (it->second != cache_status.is_cached_on_disk) {
          if (table_key.db_id == catalog.getDatabaseId()) {
            const auto td = catalog.getMetadataForTable(table_key.table_id, false);
            CHECK(td);
            if (td->isForeignTable()) {
              inconsistent_table_names.emplace(td->tableName);
            }
          } else {
            const auto catalog_2 =
                Catalog_Namespace::SysCatalog::instance().getCatalog(table_key.db_id);
            CHECK(catalog_2);
            const auto td = catalog_2->getMetadataForTable(table_key.table_id, false);
            CHECK(td);
            if (td->isForeignTable()) {
              throw std::runtime_error(
                  "Table data inconsistently cached for table: " + td->tableName +
                  " in catalog: " + catalog_2->name() +
                  ". Please refresh table with the cache eviction option set.");
            }
          }
        }
      }
    }
  }
  if (!inconsistent_table_names.empty()) {
    std::string evict_query{"REFRESH FOREIGN TABLES " +
                            join(inconsistent_table_names, ", ") +
                            " WITH (evict = 'true');"};
    leaf_aggregator->forwardQueryToLeavesUnlocked(parent_session_info, evict_query);
    LOG(WARNING) << "Table data inconsistently cached for the following tables: "
                 << shared::printContainer(inconsistent_table_names);
    return true;
  }
  return false;
}

std::shared_ptr<ResultSet> reduce_leaf_results(
    const size_t executor_id,
    const std::vector<TargetInfo>& target_infos,
    const std::vector<std::shared_ptr<ResultSet>>& leaf_results,
    const TMergeType::type merge_type,
    std::shared_ptr<ResultSet> empty_result_set) {
  std::shared_ptr<ResultSet> reduced_rs;
  if (merge_type == TMergeType::UNION) {
    if (leaf_results.empty()) {
      reduced_rs = empty_result_set;
    } else {
      reduced_rs = leaf_results.front();
      auto const first_target_idx = result_set::first_dict_encoded_idx(target_infos);
      if (first_target_idx) {
        reduced_rs->translateDictEncodedColumns(target_infos, *first_target_idx);
      }
      for (size_t i = 1; i < leaf_results.size(); ++i) {
        if (first_target_idx) {
          leaf_results[i]->translateDictEncodedColumns(target_infos, *first_target_idx);
        }
        reduced_rs->append(*leaf_results[i]);
      }
    }
  } else {
    check_leaf_layout_consistency(leaf_results);
    std::vector<ResultSet*> leaf_results_ptrs;
    for (auto& result : leaf_results) {
      leaf_results_ptrs.push_back(result.get());
    }
    ResultSetManager rs_manager;
    if (leaf_results_ptrs.size() == 1) {
      reduced_rs = leaf_results.front();
      rs_manager.rewriteVarlenAggregates(reduced_rs.get());
    } else if (leaf_results_ptrs.size() > 1) {
      rs_manager.reduce(leaf_results_ptrs, executor_id);
      auto rs_manager_rs = rs_manager.getOwnResultSet();
      reduced_rs = rs_manager_rs ? rs_manager_rs : leaf_results.front();
    } else {
      reduced_rs = empty_result_set;
    }
  }
  return reduced_rs;
}

struct WriteQueryParams {
  bool is_write_query_step{false};
  const TableDescriptor* table_descriptor{nullptr};
  std::vector<Catalog_Namespace::TableEpochInfo> table_epochs;
  int32_t db_id{0};
};

WriteQueryParams get_write_query_params(
    LeafAggregator* leaf_aggregator,
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const RelAlgNode* rel_alg_node) {
  WriteQueryParams params;
  if (auto target = dynamic_cast<const ModifyManipulationTarget*>(rel_alg_node);
      target && (target->isUpdateViaSelect() || target->isDeleteViaSelect())) {
    params.table_descriptor = target->getModifiedTableDescriptor();
    const auto catalog = target->getModifiedTableCatalog();
    CHECK(catalog);
    const auto db_id = catalog->getDatabaseId();
    params.table_epochs = leaf_aggregator->getLeafTableEpochs(
        parent_session_info, db_id, params.table_descriptor->tableId);
    params.db_id = db_id;
    params.is_write_query_step = true;
  } else {
    params.is_write_query_step = false;
  }
  return params;
}

}  // namespace

struct QueryStepMeta {
  TRowDescriptor row_desc;
  TMergeType::type merge_type{TMergeType::REDUCE};
  unsigned node_id{0};
};

/**
 * @brief Manages state for executing multi-step queries on the leaf nodes.
 * Dispatches the first query step to all leaf nodes and waits for the result. On return
 * from each leaf, aggregates results and returns a single result set.
 */
struct QueryStepExecutor {
  QueryStepExecutor(std::vector<std::unique_ptr<PersistentLeafClient>>& leaves)
      : leaves(leaves) {}

  std::tuple<QueryStepMeta, std::shared_ptr<ResultSet>> execute(
      RelAlgExecutor& ra_executor,
      std::vector<TPendingQuery>& pending_queries,
      const int64_t subquery_id,
      const std::string& start_time_str,
      const bool replicated,
      const bool just_explain) {
    QueryStepMeta ret;
    std::vector<std::shared_ptr<ResultSet>> leaf_results;

    std::vector<TargetInfo> target_infos;

    std::vector<std::future<std::unique_ptr<ResultSet>>> leaf_futures;
    for (size_t leaf_idx = 0; leaf_idx < leaves.size(); ++leaf_idx) {
      leaf_futures.emplace_back(std::async(
          std::launch::async,
          [this,
           &ret,
           &pending_queries,
           &ra_executor,
           &start_time_str,
           &target_infos,
           &subquery_id,
           leaf_idx] {
            TStepResult step_result;
            const auto& leaf = leaves[leaf_idx];
            const auto time_to_execute = measure<>::execution([&]() {
              leaf->execute_query_step(
                  step_result, pending_queries[leaf_idx], subquery_id, start_time_str);
            });
            std::unique_ptr<ResultSet> unserialized_result_set;
            const auto time_to_unserialize = measure<>::execution([&]() {
              unserialized_result_set = ResultSet::unserialize(
                  step_result.serialized_rows, ra_executor.getExecutor());
            });
            LOG(INFO) << "Leaf " << std::to_string(leaf_idx) << " executed in "
                      << time_to_execute << " ms, entry_count("
                      << step_result.serialized_rows.descriptor.entry_count
                      << "), unserialized "
                      << step_result.serialized_rows.buffers_total_size
                      << " bytes of results in " << time_to_unserialize << " ms.";
            std::lock_guard<std::mutex> lock(leaves_mutex);
            if (leaf_idx == 0) {
              execution_finished = step_result.execution_finished;
              ret.merge_type = step_result.merge_type;
              ret.row_desc = step_result.row_desc;
              ret.node_id = step_result.node_id;
              target_infos = unserialized_result_set->getTargetInfos();
            }
            return unserialized_result_set;
          }));
    }

    for (auto& leaf_future : leaf_futures) {
      leaf_future.wait();
    }

    for (size_t leaf_idx = 0; leaf_idx < leaf_futures.size(); ++leaf_idx) {
      auto& leaf_future = leaf_futures[leaf_idx];
      auto result_set = leaf_future.get();
      if (!result_set->definitelyHasNoRows()) {
        if (just_explain) {
          const auto explanation_rs = std::shared_ptr<ResultSet>(result_set.release());
          return {ret, explanation_rs};
        }
        leaf_results.emplace_back(result_set.release());
      }
      if (replicated) {
        break;
      }
    }
    auto execute_id = ra_executor.getExecutor()->getExecutorId();
    QueryMemoryDescriptor empty_query_mem_desc{};
    auto empty_result_set = std::make_shared<ResultSet>(
        target_infos, ExecutorDeviceType::CPU, empty_query_mem_desc, nullptr, 0, 0);
    auto reduced_rs = reduce_leaf_results(
        execute_id, target_infos, leaf_results, ret.merge_type, empty_result_set);

    return {ret, reduced_rs};
  }

  TMergeType::type merge_type = TMergeType::REDUCE;

  std::vector<std::unique_ptr<PersistentLeafClient>>& leaves;
  std::mutex leaves_mutex;

  bool execution_finished{false};
};

AggregatedResult LeafAggregator::execute(
    Executor* executor,
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const std::string& query_ra,
    const std::string& query_str,
    const std::string& query_start_time_str,
    const ExecutionOptions& eo,
    const bool is_update_delete,
    RenderInfo* render_info,
    std::vector<std::vector<size_t>> outer_fragment_indices) {
  CHECK(executor);
  const auto clock_begin = timer_start();
  auto query_session = parent_session_info.get_session_id();
  bool allow_runtime_query_interrupt = eo.allow_runtime_query_interrupt;
  if (allow_runtime_query_interrupt) {
    // now this query waits the unlocking of execution_mutex
    // `executor_locked` is required to support interrupting pending query
    // enable `executor_locked_`
    //      grab `execution_lock`
    //          kernel execution
    //      release `execution_lock`
    // disable`executor_locked_`
    while (true) {
      {
        // wait until the executor_lock is released
        // use a mutex here to prevent a possible race condition when accessing the
        // executor_locked_
        std::lock_guard<std::mutex> flag_lock(pending_query_mutex_);
        if (!executor_locked_) {
          // enable the flag before the execution_lock is acquired
          // remaining threads are still waiting this flag
          executor_locked_ = true;
          break;
        }
      }
      try {
        executor->checkPendingQueryStatus(query_session);
      } catch (QueryExecutionError& e) {
        if (e.hasErrorCode(ErrorCode::INTERRUPTED)) {
          throw std::runtime_error(
              "Query execution has been interrupted (pending query)");
        }
        throw e;
      } catch (...) {
        throw std::runtime_error("Checking pending query status failed: unknown error");
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
  }
  std::lock_guard<std::mutex> execution_lock(execution_mutex_);
  ScopeGuard unlock = [this, &allow_runtime_query_interrupt] {
    if (allow_runtime_query_interrupt) {
      std::lock_guard<std::mutex> flag_lock(pending_query_mutex_);
      // disable the flag after the execution_lock is released
      executor_locked_ = false;
    }
  };
  const auto queue_time_ms = timer_stop(clock_begin);
  auto const rel_alg_dag = RelAlgDagBuilder::buildDag(query_ra, true);
  auto pending_queries = startQueryOnLeaves(parent_session_info,
                                            *rel_alg_dag,
                                            query_str,
                                            query_start_time_str,
                                            eo.just_explain,
                                            outer_fragment_indices);

  if (ensure_foreign_table_cache_consistency(
          pending_queries, parent_session_info, this)) {
    // Restart query execution, since table chunk metadata may have changed due to disk
    // cache eviction.
    pending_queries = startQueryOnLeaves(parent_session_info,
                                         *rel_alg_dag,
                                         query_str,
                                         query_start_time_str,
                                         eo.just_explain,
                                         outer_fragment_indices);
  }
  // Don't support inconsistent catalogs or replicated table size across leaves, we need
  // to add an API for retrieving tables at a given generation in the fragmenter.
  check_query_tables_consistency(pending_queries);
  aggregate_table_generations(pending_queries);
  const auto column_ranges = aggregate_leaf_ranges(pending_queries);
  auto string_dictionary_generations = aggregate_dictionary_generations(pending_queries);

  // Update the dictionary generations for foreign tables.
  // We already have the list of tables as the keys in column_ranges, so reuse them.
  for (const auto& col_range : column_ranges) {
    const auto cat =
        Catalog_Namespace::SysCatalog::instance().getCatalog(col_range.db_id);
    CHECK(cat);
    update_foreign_table_dictionary_generations(
        col_range.table_id, col_range.col_id, *cat, string_dictionary_generations);
  }

  for (auto& pending_query : pending_queries) {
    pending_query.column_ranges = column_ranges;
    pending_query.dictionary_generations = string_dictionary_generations;
    pending_query.parent_session_id = parent_session_info.get_session_id();
  }

  heavyai::unique_lock<heavyai::shared_mutex> executor_lock(executor->execute_mutex_);
  if (allow_runtime_query_interrupt) {
    executor->updateQuerySessionStatus(
        parent_session_info.get_session_id(),
        query_start_time_str,
        QuerySessionStatus::QueryStatus::RUNNING_QUERY_KERNEL);
  }
  RelAlgExecutor ra_executor(executor, query_ra, parent_session_info);
  ra_executor.prepareLeafExecution(
      ThriftSerializers::column_ranges_from_thrift(column_ranges),
      ThriftSerializers::string_dictionary_generations_from_thrift(
          string_dictionary_generations),
      {});
  ScopeGuard row_set_holder = [&ra_executor] { ra_executor.cleanupPostExecution(); };
  executor->table_generations_ = ra_executor.computeTableGenerations();

  const auto subqueries = ra_executor.getSubqueries();
  auto ed_seq = RaExecutionSequence(&ra_executor.getRootRelAlgNode(),
                                    executor,
                                    eo.just_validate,
                                    /*build_sequence=*/false);
  // maximum number of queries / subqueries is 1 less than int32_t max, to allow the
  // counter to spill over
  CHECK_LT(subqueries.size(), static_cast<size_t>(std::numeric_limits<int32_t>::max()));
  CHECK_LT(ed_seq.size(), static_cast<size_t>(std::numeric_limits<int32_t>::max()));
  if (eo.just_explain && !subqueries.empty()) {
    throw std::runtime_error("EXPLAIN is not supported with sub-queries");
  }

  QueryStepExecutor step_executor(is_update_delete ? leaves_no_timeout_ : leaves_);

  // TODO: why not run on GPU?
  CompilationOptions co = CompilationOptions::defaults(ExecutorDeviceType::CPU);

  auto query_sequence_executor = [this,
                                  &step_executor,
                                  &subqueries,
                                  &pending_queries,
                                  &queue_time_ms,
                                  &query_start_time_str,
                                  &co,
                                  &eo,
                                  &executor_lock,
                                  &parent_session_info](
                                     const int64_t subquery_id,
                                     RaExecutionSequence& sequence,
                                     RelAlgExecutor& ra_executor,
                                     RenderInfo* render_info) -> AggregatedResult {
    int32_t crt_query_step_idx = -1;
    CHECK(executor_lock.owns_lock());
    while (!step_executor.execution_finished) {
      auto next_desc = sequence.next();
      CHECK(next_desc);
      CHECK_LT(++crt_query_step_idx, static_cast<int32_t>(sequence.size()));
      auto step_ra = next_desc->getBody();
      CHECK(step_ra);

      auto prev_desc = sequence.prev();
      bool replicated =
          input_is_replicated(step_ra, prev_desc ? prev_desc->getBody() : nullptr);

      QueryStepMeta step_result_meta;
      std::shared_ptr<ResultSet> reduced_rs;
      WriteQueryParams write_query_params =
          get_write_query_params(this, parent_session_info, step_ra);
      try {
        std::tie(step_result_meta, reduced_rs) =
            step_executor.execute(ra_executor,
                                  pending_queries,
                                  subquery_id,
                                  query_start_time_str,
                                  replicated,
                                  eo.just_explain);
      } catch (...) {
        if (write_query_params.is_write_query_step) {
          CHECK_GT(write_query_params.db_id, 0);
          setLeafTableEpochs(parent_session_info,
                             write_query_params.db_id,
                             write_query_params.table_epochs);
        }
        throw;
      }

      std::vector<TargetMetaInfo> target_meta_infos;
      if (eo.just_explain) {
        target_meta_infos.emplace_back("Explanation", SQLTypeInfo(kTEXT, true));
      } else {
        target_meta_infos =
            ThriftSerializers::target_meta_infos_from_thrift(step_result_meta.row_desc);
      }
      AggregatedResult leaves_result{reduced_rs, target_meta_infos};

      if (eo.just_explain) {
        return leaves_result;
      }
      ra_executor.addLeafResult(step_result_meta.node_id, leaves_result);

      const auto next_leaf_step_id = sequence.nextStepId(/*after_broadcast=*/true);
      size_t additional_steps_to_execute = 0;
      if (next_leaf_step_id) {
        CHECK_GT(static_cast<int32_t>(*next_leaf_step_id), crt_query_step_idx);
        additional_steps_to_execute =
            static_cast<int32_t>(*next_leaf_step_id) - crt_query_step_idx - 1;
      }

      for (size_t i = 0; i < additional_steps_to_execute; i++) {
        sequence.next();
      }

      CHECK_LE(crt_query_step_idx + static_cast<int32_t>(additional_steps_to_execute),
               static_cast<int32_t>(sequence.size()));
      VLOG(1) << "Executing " << additional_steps_to_execute + 1
              << " query step(s) on the aggregator for query step " << crt_query_step_idx
              << " of " << sequence.totalDescriptorsCount() - 1;

      auto crt_execution_interval = std::make_pair<size_t, size_t>(
          crt_query_step_idx, crt_query_step_idx + additional_steps_to_execute + 1);

      const bool is_final_step = (sequence.executionFinished() && subquery_id == -1);
      const auto aggregated_result =
          ra_executor.executeRelAlgSubSeq(sequence,
                                          crt_execution_interval,
                                          co,
                                          eo,
                                          is_final_step ? render_info : nullptr,
                                          0);

      crt_query_step_idx += additional_steps_to_execute;

      auto aggregated_result_rows = aggregated_result.getRows();
      CHECK(aggregated_result_rows);

      if (is_final_step) {
        executor_lock.unlock();
        ra_executor.executePostExecutionCallback();
        aggregated_result_rows->setQueueTime(queue_time_ms);
        return {aggregated_result_rows, aggregated_result.getTargetsMeta()};
      } else {
        VLOG(1) << "Broadcasting result for step " << crt_query_step_idx;
        auto row_targets_meta = aggregated_result.getTargetsMeta();
        const bool is_final_subquery_result =
            subquery_id >= 0 && sequence.executionFinished();
        broadcastResultSet(
            aggregated_result_rows.get(),
            subquery_id,
            is_final_subquery_result,
            ThriftSerializers::target_meta_infos_to_thrift(row_targets_meta),
            pending_queries);
        if (is_final_subquery_result) {
          CHECK_GE(subquery_id, 0);
          auto current_subquery = subqueries[static_cast<size_t>(subquery_id)];
          CHECK(current_subquery);
          current_subquery->setExecutionResult(
              std::make_shared<ExecutionResult>(aggregated_result));
          return {aggregated_result_rows, aggregated_result.getTargetsMeta()};
        }
      }
    }
    UNREACHABLE();
    return {nullptr, {}};
  };

  // execute subqueries
  for (size_t i = 0; i < subqueries.size(); i++) {
    auto current_subquery = subqueries[i];
    RaExecutionSequence subquery_sequence(current_subquery->getRelAlg(),
                                          executor,
                                          eo.just_validate,
                                          /*build_sequence=*/false);
    RelAlgExecutor subquery_executor(executor);
    query_sequence_executor(i, subquery_sequence, subquery_executor, nullptr);
  }

  // execute main query
  auto final_results = query_sequence_executor(-1, ed_seq, ra_executor, render_info);
  CHECK(step_executor.execution_finished);
  return final_results;
}

#ifdef HAVE_RENDERING
namespace {

QueryRenderer::RawRenderData unserialize_raw_render_data(
    const TRawPixelData& thrift_raw_pixel_data) {
  QueryRenderer::RawRenderData rtn_render_data(thrift_raw_pixel_data.width,
                                               thrift_raw_pixel_data.height);
  for (auto& pass_itr : thrift_raw_pixel_data.render_pass_map) {
    std::vector<std::byte> row_ids_A(pass_itr.second.row_ids_A.size());
    std::vector<std::byte> row_ids_B(pass_itr.second.row_ids_B.size());
    std::vector<std::byte> table_ids(pass_itr.second.table_ids.size());

    // not using std::copy in any of this because sources are std::string
    // and the std::copy iterators aren't compatible with std::byte
    memcpy(row_ids_A.data(),
           pass_itr.second.row_ids_A.data(),
           pass_itr.second.row_ids_A.size());
    memcpy(row_ids_B.data(),
           pass_itr.second.row_ids_B.data(),
           pass_itr.second.row_ids_B.size());
    memcpy(table_ids.data(),
           pass_itr.second.table_ids.data(),
           pass_itr.second.table_ids.size());

    if (pass_itr.second.pixels.size()) {
      std::vector<std::byte> pixels(pass_itr.second.pixels.size());
      memcpy(pixels.data(), pass_itr.second.pixels.data(), pass_itr.second.pixels.size());
      rtn_render_data.addCompressedColorRenderPass(pass_itr.first,
                                                   thrift_raw_pixel_data.width,
                                                   thrift_raw_pixel_data.height,
                                                   pass_itr.second.num_pixel_channels,
                                                   pass_itr.second.num_pixel_samples,
                                                   std::move(pixels),
                                                   std::move(row_ids_A),
                                                   std::move(row_ids_B),
                                                   std::move(table_ids));
    } else {
      std::vector<std::byte> accum_data(pass_itr.second.accum_data.size());
      memcpy(accum_data.data(),
             pass_itr.second.accum_data.data(),
             pass_itr.second.accum_data.size());
      rtn_render_data.addCompressedAccumulationRenderPass(pass_itr.first,
                                                          thrift_raw_pixel_data.width,
                                                          thrift_raw_pixel_data.height,
                                                          pass_itr.second.accum_depth,
                                                          std::move(accum_data),
                                                          std::move(row_ids_A),
                                                          std::move(row_ids_B),
                                                          std::move(table_ids));
    }
  }
  return rtn_render_data;
}

}  // namespace

std::vector<TPendingRenderQuery> LeafAggregator::startRenderOnLeaves(
    const ::QueryRenderer::RenderSession& render_session) {
  auto leaf_session_ids = getClientSessionIds(render_session.getKey().getSessionInfo());
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());
  std::vector<std::future<TPendingRenderQuery>> leaf_futures;
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    leaf_futures.emplace_back(std::async(
        std::launch::async, [leaf_idx, &leaf_session_ids, &render_session, this] {
          TPendingRenderQuery pending_render;
          try {
            leaves_[leaf_idx]->start_render_query(pending_render,
                                                  leaf_session_ids[leaf_idx],
                                                  render_session.getWidgetId(),
                                                  leaf_idx,
                                                  render_session.getVegaJSON());
          } catch (const TException&) {
            const auto credentials =
                getSessionCredentials(render_session.getKey().getSessionInfo());
            leaf_session_ids[leaf_idx] = leaves_[leaf_idx]->connect(
                credentials.user, credentials.passwd, credentials.dbname);
            leaves_[leaf_idx]->start_render_query(pending_render,
                                                  leaf_session_ids[leaf_idx],
                                                  render_session.getWidgetId(),
                                                  leaf_idx,
                                                  render_session.getVegaJSON());
          }
          return pending_render;
        }));
  }
  for (auto& leaf_future : leaf_futures) {
    leaf_future.wait();
  }
  std::vector<TPendingRenderQuery> pending_renders;
  for (auto& leaf_future : leaf_futures) {
    pending_renders.push_back(leaf_future.get());
  }
  return pending_renders;
}

QueryRenderer::RenderRequestInfo LeafAggregator::render(
    const std::string& nonce,
    QueryRenderer::QueryRenderManager* render_manager,
    const QueryRenderer::RenderSession& render_session,
    QueryRenderer::RenderQueryRunnerUqPtr render_query_runner) {
  // Note: not doing the typical locking of execution_mutex_ & leaf_sessions_mutex_
  // upfront here because they could be needed doing when executing aggregation queries.
  // These locks will be acquired later on when rendering on the leaves is requested.
  CHECK(render_manager);
  bool run_leaf_renders = false;
  bool rerun_agg_render = false;

  // grab render lock from render_manager
  // NOTE: this follows a similar pattern to QueryRenderer::PendingRenderClosure class
  // used by the leaves.
  // TODO(croot): re-use PendingRenderClosure class specialized for aggregator renders?
  std::lock_guard<std::mutex> render_lock(render_manager->render_mutex_);
  ScopeGuard renderCleanup = [&render_manager, &render_session] {
    render_manager->cleanupDistributedRender(render_session);
  };

  auto render_timer = std::make_shared<::QueryRenderer::RenderQueryExecuteTimer>();

  // @TODO render session must be complete before this
  render_manager->setDistributedExecutionParamsInternal(
      render_session,
      std::move(render_query_runner),
      render_timer,
      ::QueryRenderer::QueryRenderManager::kAggregatorNodeIndex);
  render_manager->executeDistributedParseInternal(render_session, render_timer);

  auto render_result = render_manager->executeCustomDistributedRenderInternal(
      render_session,
      [&render_manager, &run_leaf_renders, &rerun_agg_render](auto& active_ctx) {
        auto num_agg_layers =
            active_ctx.getAggregationContext().getNumAggRenderableMarks();

        // retrieves the number of aggregator marks that only reference agg data. A mark
        // that uses aggregated query data could also reference non-agg query data via a
        // data reference in a scale.
        auto num_agg_solo_layers =
            active_ctx.getAggregationContext().getNumSoloAggRenderableMarks();

        auto num_total_layers = active_ctx.getNumTotalMarks();
        CHECK_LE(num_agg_solo_layers, num_agg_layers);
        rerun_agg_render = num_agg_solo_layers < num_agg_layers;
        if (num_agg_layers && !rerun_agg_render) {
          if (num_agg_layers < num_total_layers) {
            run_leaf_renders = true;
            return QueryRenderer::RenderRequestInfo::RenderOutput(
                render_manager->getRenderer().renderRawData(active_ctx));
          } else {
            return QueryRenderer::RenderRequestInfo::RenderOutput(
                render_manager->getRenderer().renderToPixels(active_ctx));
          }
        } else {
          run_leaf_renders = true;
          return QueryRenderer::RenderRequestInfo::RenderOutput(
              QueryRenderer::RawRenderData());
        }
      },
      render_timer);

  auto clock_begin = timer_start();
  std::lock_guard<std::mutex> execution_lock(execution_mutex_);
  const auto queue_time_ms = timer_stop(clock_begin);

  std::mutex leaves_mutex;
  std::vector<int64_t> leaf_execute_times(leaves_.size());
  std::vector<int64_t> leaf_render_times(leaves_.size());
  std::vector<QueryRenderer::RawRenderData> leaf_pixel_buffers;
  TRenderAggDataMap merged_data;
  const auto map_byte_sz = convertAggDataMapForThrift(
      merged_data, render_manager->getDistributedMergeData(render_session));
  if (map_byte_sz) {
    if (map_byte_sz > DBHandler::max_bytes_for_thrift()) {
      throw std::runtime_error(
          "Render aggregator data map is too big to transfer to leaves. Data size: " +
          std::to_string(map_byte_sz) + " bytes. Max size: " +
          std::to_string(DBHandler::max_bytes_for_thrift()) + " bytes.");
    }
    LOG(INFO) << "Render aggregated data serialized to " << map_byte_sz
              << " on aggregator.";
  }

  size_t leaf_idx = 0;
  bool render_finished = false;
  auto pending_renders = startRenderOnLeaves(render_session);
  try {
    while (!render_finished) {
      std::vector<std::future<TRenderStepResult>> leaf_parse_futures;
      for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
        leaf_parse_futures.emplace_back(
            std::async(std::launch::async,
                       [&render_finished,
                        &leaves_mutex,
                        &pending_renders,
                        &merged_data,
                        leaf_idx,
                        this] {
                         TRenderStepResult step_result;
                         const auto& leaf = leaves_[leaf_idx];
                         leaf->execute_next_render_step(
                             step_result, pending_renders[leaf_idx], merged_data);
                         std::lock_guard<std::mutex> lock(leaves_mutex);
                         if (leaf_idx == 0) {
                           if (!step_result.merge_data.size()) {
                             render_finished = true;
                           }
                         }
                         return step_result;
                       }));
      }
      for (auto& leaf_future : leaf_parse_futures) {
        leaf_future.wait();
      }

      CHECK(leaf_parse_futures.size());
      if (render_finished) {
        for (leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
          auto& leaf_future = leaf_parse_futures[leaf_idx];
          const auto& leaf_render_step_data = leaf_future.get();
          leaf_execute_times[leaf_idx] += leaf_render_step_data.execution_time_ms;
          leaf_render_times[leaf_idx] += leaf_render_step_data.render_time_ms;

          leaf_pixel_buffers.push_back(
              unserialize_raw_render_data(leaf_render_step_data.raw_pixel_data));
        }
      } else {
        std::vector<TRenderStepResult> leaf_render_steps_data;
        for (leaf_idx = 0; leaf_idx < leaf_parse_futures.size(); ++leaf_idx) {
          leaf_render_steps_data.push_back(leaf_parse_futures[leaf_idx].get());
          leaf_execute_times[leaf_idx] += leaf_render_steps_data.back().execution_time_ms;
          leaf_render_times[leaf_idx] += leaf_render_steps_data.back().render_time_ms;
        }
        merged_data =
            ::QueryRenderer::mergeDistributedRenderStepResults(leaf_render_steps_data);

        render_manager->setDistributedMergeData(
            render_session, ::QueryRenderer::convertThriftAggDataMap(merged_data));
      }
    }
  } catch (std::exception& e) {
    throw std::runtime_error("Got an error on leaf idx " + std::to_string(leaf_idx) +
                             ". Leaf error: " + e.what());
  }

  auto max_render_time_itr =
      std::max_element(leaf_render_times.begin(), leaf_render_times.end());
  auto max_leaf_render_time =
      (max_render_time_itr != leaf_render_times.end() ? *max_render_time_itr : 0);
  auto max_execute_time_itr =
      std::max_element(leaf_execute_times.begin(), leaf_execute_times.end());
  auto max_leaf_execute_time =
      (max_execute_time_itr != leaf_execute_times.end() ? *max_execute_time_itr : 0);
  if (run_leaf_renders) {
    if (rerun_agg_render) {
      render_result =
          render_manager->executeDistributedRenderInternal(render_session, render_timer);
    }

    if (auto agg_render_raw_data =
            boost::get<QueryRenderer::RawRenderData>(&(render_result.renderData))) {
      leaf_pixel_buffers.push_back(*agg_render_raw_data);
    }

    clock_begin = timer_start();
    auto pixels = render_manager->executeDistributedCompositeRenderInternal(
        render_session, leaf_pixel_buffers);
    auto total_render_time = timer_stop(clock_begin) +
                             render_result.total_render_time_ms + max_leaf_render_time;
    auto total_execute_time =
        render_result.total_execution_time_ms - queue_time_ms + max_leaf_execute_time;
    render_result = {std::move(pixels), total_execute_time, total_render_time};
  } else {
    auto total_render_time = render_result.total_render_time_ms + max_leaf_render_time;
    auto total_execute_time =
        render_result.total_execution_time_ms - queue_time_ms + max_leaf_execute_time;
    render_result.total_execution_time_ms = total_execute_time;
    render_result.total_render_time_ms = total_render_time;
  }

  return render_result;
}

TPixelTableRowResult LeafAggregator::getResultRowForPixelOnLeaf(
    const ::QueryRenderer::RenderSessionKey& render_session_key,
    const TPixel& pixel,
    const std::map<std::string, std::vector<std::string>>& table_col_names,
    const bool column_format,
    const int32_t pixelRadius,
    const std::string& nonce,
    const size_t leaf_idx) {
  std::lock_guard<std::mutex> execution_lock(execution_mutex_);  // feels like overkill
  auto leaf_session_ids = getClientSessionIds(render_session_key.getSessionInfo());
  CHECK_LT(leaf_idx, leaves_.size());
  TPixelTableRowResult hittest_result;
  leaves_[leaf_idx]->get_result_row_for_pixel(hittest_result,
                                              leaf_session_ids[leaf_idx],
                                              render_session_key.widget_id,
                                              pixel,
                                              table_col_names,
                                              column_format,
                                              pixelRadius,
                                              nonce);
  return hittest_result;
}
#endif  // HAVE_RENDERING

void LeafAggregator::leafCatalogConsistencyCheck(
    const Catalog_Namespace::SessionInfo& parent_session_info) {
  std::lock_guard<std::mutex> execution_lock(execution_mutex_);

  const auto& cat = parent_session_info.getCatalog();
  auto td_list = cat.getAllTableMetadata();
  if (td_list.empty()) {
    return;
  }
  td_list.sort(compare_td_id);
  const auto last_td = td_list.back();
  TTableMeta td_table_meta;
  td_table_meta.table_name = last_td->tableName;
  td_table_meta.num_cols = last_td->nColumns;
  td_table_meta.is_view = last_td->isView;
  td_table_meta.is_replicated = table_is_replicated(last_td);
  td_table_meta.shard_count = last_td->nShards;
  td_table_meta.max_rows = last_td->maxRows;
  td_table_meta.max_table_id = last_td->tableId;

  auto leaf_session_ids = getClientSessionIds(parent_session_info);
  std::vector<std::future<TTableMeta>> leaf_futures;
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    leaf_futures.emplace_back(
        std::async(std::launch::async, [leaf_idx, &leaf_session_ids, &last_td, this] {
          TTableMeta ret;
          ret = leaves_[leaf_idx]->check_table_consistency(leaf_session_ids[leaf_idx],
                                                           last_td->tableId);
          return ret;
        }));
  }
  for (auto& leaf_future : leaf_futures) {
    leaf_future.wait();
  }
  size_t leaf_idx = 0;
  for (auto& leaf_future : leaf_futures) {
    const auto leaf_table_meta = leaf_future.get();
    if (last_td->tableId != leaf_table_meta.max_table_id) {
      throw std::runtime_error(
          "Table consistency check failed.  On the aggregator, last table id is " +
          std::to_string(last_td->tableId) + ", on leaf " + std::to_string(leaf_idx) +
          " last table id " + std::to_string(leaf_table_meta.max_table_id));
    }
    if (leaf_table_meta != td_table_meta) {
      throw std::runtime_error(
          "Table consistency check failed.  On the aggregator, table id " +
          std::to_string(last_td->tableId) + " has name " + last_td->tableName +
          ", on leaf " + std::to_string(leaf_idx) + " it has name " +
          leaf_table_meta.table_name);
    }
    leaf_idx++;
  }
}

std::map<size_t, TQueryResult> LeafAggregator::forwardQueryToLeaves(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const std::string& query_str) {
  std::lock_guard<std::mutex> execution_lock(execution_mutex_);
  return forwardQueryToLeavesUnlocked(parent_session_info, query_str);
}

std::map<size_t, TQueryResult> LeafAggregator::forwardQueryToLeavesUnlocked(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const std::string& query_str) {
  auto leaf_session_ids = getClientSessionIds(parent_session_info);
  std::vector<std::future<std::pair<size_t, TQueryResult>>> leaf_futures;
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    leaf_futures.emplace_back(
        std::async(std::launch::async, [&leaf_session_ids, &query_str, leaf_idx, this] {
          TQueryResult query_result;
          leaves_[leaf_idx]->sql_execute(
              query_result, leaf_session_ids[leaf_idx], query_str, true, "");
          return std::make_pair(leaf_idx, query_result);
        }));
  }
  for (auto& leaf_future : leaf_futures) {
    leaf_future.wait();
  }
  std::map<size_t, TQueryResult> results;
  for (auto& leaf_future : leaf_futures) {
    results.insert(leaf_future.get());
  }
  return results;
}

TQueryResult LeafAggregator::forwardQueryToLeaf(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const std::string& query_str,
    const size_t leaf_idx) {
  std::lock_guard<std::mutex> execution_lock(execution_mutex_);  // feels like overkill
  auto leaf_session_ids = getClientSessionIds(parent_session_info);
  CHECK_LT(leaf_idx, leaves_.size());
  TQueryResult query_result;
  leaves_[leaf_idx]->sql_execute(
      query_result, leaf_session_ids[leaf_idx], query_str, true, "");
  return query_result;
}

void LeafAggregator::insertChunksToLeaf(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const size_t leaf_idx,
    const TInsertChunks& thrift_insert_chunks) {
  auto leaf_session_ids = getClientSessionIds(parent_session_info);
  CHECK_LT(leaf_idx, leaves_no_timeout_.size());
  leaves_no_timeout_[leaf_idx]->insert_chunks(leaf_session_ids[leaf_idx],
                                              thrift_insert_chunks);
}

void LeafAggregator::insertDataToLeaf(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const size_t leaf_idx,
    const TInsertData& thrift_insert_data) {
  auto leaf_session_ids = getClientSessionIds(parent_session_info);
  CHECK_LT(leaf_idx, leaves_no_timeout_.size());
  leaves_no_timeout_[leaf_idx]->insert_data(leaf_session_ids[leaf_idx],
                                            thrift_insert_data);
}

void LeafAggregator::checkpointLeaves(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const int32_t logical_table_id) {
  const auto& catalog = parent_session_info.getCatalog();
  const auto db_id = catalog.getDatabaseId();
  const auto table_epochs =
      getLeafTableEpochs(parent_session_info, db_id, logical_table_id);

  auto leaf_session_ids = getClientSessionIds(parent_session_info);
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());
  std::vector<std::future<void>> leaf_futures;
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    leaf_futures.emplace_back(std::async(
        std::launch::async, [logical_table_id, &leaf_session_ids, leaf_idx, this] {
          const auto& leaf = leaves_[leaf_idx];
          leaf->checkpoint(leaf_session_ids[leaf_idx], logical_table_id);
        }));
  }

  for (auto& leaf_future : leaf_futures) {
    leaf_future.wait();
  }

  try {
    for (auto& leaf_future : leaf_futures) {
      leaf_future.get();
    }
  } catch (...) {
    setLeafTableEpochs(parent_session_info, db_id, table_epochs);
    throw;
  }
}

int32_t LeafAggregator::get_table_epochLeaf(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const int32_t db_id,
    const int32_t table_id) {
  auto leaf_session_ids = getClientSessionIds(parent_session_info);
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());
  std::vector<std::future<int32_t>> leaf_futures;
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    leaf_futures.emplace_back(std::async(
        std::launch::async, [db_id, table_id, &leaf_session_ids, leaf_idx, this] {
          const auto& leaf = leaves_[leaf_idx];
          return leaf->get_table_epoch(leaf_session_ids[leaf_idx], db_id, table_id);
        }));
  }
  for (auto& leaf_future : leaf_futures) {
    leaf_future.wait();
  }
  int32_t epoch = 0;
  bool first = true;
  for (auto& leaf_future : leaf_futures) {
    auto leaf_epoch = leaf_future.get();
    if (first) {
      epoch = leaf_epoch;
      first = false;
    } else {
      if (leaf_epoch != epoch) {
        // oh dear the leaves do not agree on the epoch for this table
        LOG(ERROR) << "Epochs on leaves do not all agree on table id " << table_id
                   << " db id  " << db_id << " epoch " << epoch << " leaf_epoch "
                   << leaf_epoch;
        return -1;
      }
    }
    epoch = leaf_epoch;
  }
  return epoch;
}

void LeafAggregator::set_table_epochLeaf(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const int32_t db_id,
    const int32_t table_id,
    const int32_t new_epoch) {
  auto leaf_session_ids = getClientSessionIds(parent_session_info);
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());
  std::vector<std::future<void>> leaf_futures;
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    leaf_futures.emplace_back(std::async(
        std::launch::async,
        [db_id, table_id, new_epoch, &leaf_session_ids, leaf_idx, this] {
          const auto& leaf = leaves_[leaf_idx];
          leaf->set_table_epoch(leaf_session_ids[leaf_idx], db_id, table_id, new_epoch);
        }));
  }
  for (auto& leaf_future : leaf_futures) {
    leaf_future.wait();
  }
}

std::vector<Catalog_Namespace::TableEpochInfo> LeafAggregator::getLeafTableEpochs(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const int32_t db_id,
    const int32_t table_id) {
  auto leaf_session_ids = getClientSessionIds(parent_session_info);
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());
  std::vector<std::future<std::pair<size_t, std::vector<TTableEpochInfo>>>> leaf_futures;
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    leaf_futures.emplace_back(std::async(
        std::launch::async, [db_id, table_id, &leaf_session_ids, leaf_idx, this] {
          const auto& leaf = leaves_[leaf_idx];
          return std::pair{
              leaf_idx,
              leaf->get_table_epochs(leaf_session_ids[leaf_idx], db_id, table_id)};
        }));
  }

  for (auto& leaf_future : leaf_futures) {
    leaf_future.wait();
  }

  std::vector<Catalog_Namespace::TableEpochInfo> table_epochs;
  for (auto& leaf_future : leaf_futures) {
    auto [leaf_idx, leaf_epoch_info_vector] = leaf_future.get();
    for (const auto& leaf_epoch_info : leaf_epoch_info_vector) {
      table_epochs.emplace_back(
          leaf_epoch_info.table_id, leaf_epoch_info.table_epoch, leaf_idx);
    }
  }
  return table_epochs;
}

void LeafAggregator::setLeafTableEpochs(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const int32_t db_id,
    const std::vector<Catalog_Namespace::TableEpochInfo>& table_epochs) {
  auto leaf_session_ids = getClientSessionIds(parent_session_info);
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());

  std::map<size_t, std::vector<TTableEpochInfo>> table_epochs_by_leaf_index;
  for (const auto& table_epoch : table_epochs) {
    TTableEpochInfo table_epoch_info;
    table_epoch_info.table_id = table_epoch.table_id;
    table_epoch_info.table_epoch = table_epoch.table_epoch;
    table_epoch_info.leaf_index = table_epoch.leaf_index;
    CHECK_GE(table_epoch.leaf_index, 0);
    table_epochs_by_leaf_index[table_epoch.leaf_index].emplace_back(table_epoch_info);
  }
  std::vector<std::future<void>> leaf_futures;
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    leaf_futures.emplace_back(std::async(
        std::launch::async,
        [db_id, &table_epochs_by_leaf_index, &leaf_session_ids, leaf_idx, this] {
          const auto& leaf = leaves_[leaf_idx];
          CHECK(table_epochs_by_leaf_index.find(leaf_idx) !=
                table_epochs_by_leaf_index.end());
          leaf->set_table_epochs(
              leaf_session_ids[leaf_idx], db_id, table_epochs_by_leaf_index[leaf_idx]);
        }));
  }
  for (auto& leaf_future : leaf_futures) {
    leaf_future.wait();
  }

  // Do a `get()` on each future in order to ensure that any exception that
  // may have occurred is propagated
  for (auto& leaf_future : leaf_futures) {
    leaf_future.get();
  }
}

std::vector<TPendingQuery> LeafAggregator::startQueryOnLeaves(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const RelAlgDag& rel_alg_dag,
    const std::string& query_str,
    const std::string& query_start_time_str,
    const bool just_explain,
    std::vector<std::vector<size_t>> outer_fragment_indices) {
  auto leaf_session_ids = getClientSessionIds(parent_session_info);
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());
  std::vector<std::future<TPendingQuery>> leaf_futures;

  if (outer_fragment_indices.empty()) {
    for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
      outer_fragment_indices.emplace_back();
    }
  } else {
    CHECK_EQ(outer_fragment_indices.size(), leaves_.size());
  }

  auto const serialized_rel_alg_dag = Serializer::serializeRelAlgDag(rel_alg_dag);

  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    leaf_futures.emplace_back(std::async(
        std::launch::async,
        [just_explain,
         leaf_idx,
         &leaf_session_ids,
         &parent_session_info,
         &serialized_rel_alg_dag,
         &query_start_time_str,
         &outer_fragment_indices,
         this] {
          TPendingQuery pending_query;
          try {
            leaves_[leaf_idx]->start_query(pending_query,
                                           leaf_session_ids[leaf_idx],
                                           parent_session_info.get_session_id(),
                                           serialized_rel_alg_dag,
                                           query_start_time_str,
                                           just_explain,
                                           outer_fragment_indices[leaf_idx]);
          } catch (const TException&) {
            const auto credentials = getSessionCredentials(parent_session_info);
            leaf_session_ids[leaf_idx] = leaves_[leaf_idx]->connect(
                credentials.user, credentials.passwd, credentials.dbname);
            leaves_[leaf_idx]->start_query(pending_query,
                                           leaf_session_ids[leaf_idx],
                                           parent_session_info.get_session_id(),
                                           serialized_rel_alg_dag,
                                           query_start_time_str,
                                           just_explain,
                                           outer_fragment_indices[leaf_idx]);
          }
          return pending_query;
        }));
  }
  for (auto& leaf_future : leaf_futures) {
    leaf_future.wait();
  }
  std::vector<TPendingQuery> pending_queries;
  for (auto& leaf_future : leaf_futures) {
    pending_queries.push_back(leaf_future.get());
  }
  return pending_queries;
}

namespace {

LeafSessionMap::iterator get_leaf_session_from_map(const TSessionId& session,
                                                   LeafSessionMap& session_map) {
  // Caller is required to acquire leaf_sessions_mutex
  auto session_it = session_map.find(session);
  if (session_it == session_map.end()) {
    TDBException ex;
    ex.error_msg = "Session not valid.";
    LOG(ERROR) << ex.error_msg;
    throw ex;
  }
  return session_it;
}

}  // namespace

void LeafAggregator::updateLeaves(
    const LeafHostInfo& new_leaf,
    const std::vector<std::shared_ptr<Catalog_Namespace::SessionInfo>>& sessions) {
  heavyai::lock_guard<heavyai::shared_mutex> write_lock(leaf_sessions_mutex_);
  for (const auto& session_ptr : sessions) {
    updateLeaf(new_leaf, *session_ptr);
  }
}

void LeafAggregator::updateLeaf(const LeafHostInfo& new_leaf) {
  auto node_id_eq = [&](auto const& client) {
    return client->get_leaf_host().getNodeId() == new_leaf.getNodeId();
  };
  auto leaf_itr = std::find_if(leaves_.begin(), leaves_.end(), node_id_eq);

  if (leaves_.end() != leaf_itr) {
    leaf_itr->get()->update_leaf_host(new_leaf);
  } else {
    throw std::runtime_error("LeafAggregator Update leaf failed for regular leaf " +
                             new_leaf.getNodeId());
  }

  auto leaf_no_timeout_itr =
      std::find_if(leaves_no_timeout_.begin(), leaves_no_timeout_.end(), node_id_eq);

  if (leaves_no_timeout_.end() != leaf_no_timeout_itr) {
    leaf_no_timeout_itr->get()->update_leaf_host(new_leaf);
  } else {
    throw std::runtime_error("LeafAggregator Update leaf failed for no timeout leaf " +
                             new_leaf.getNodeId());
  }
}

void LeafAggregator::updateLeaf(
    const LeafHostInfo& new_leaf,
    const Catalog_Namespace::SessionInfo& parent_session_info) {
  auto session_id = parent_session_info.get_session_id();
  auto session_it = get_leaf_session_from_map(session_id, leaf_sessions_);
  const auto& leaf_session_ids = session_it->second;
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());

  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    const auto& leaf = leaves_[leaf_idx];
    if (leaf->get_leaf_host().getNodeId() != new_leaf.getNodeId()) {
      try {
        leaf->interrupt(session_id, leaf_session_ids[leaf_idx]);
      } catch (...) {
        // Ignore any exceptions for resilient update
        LOG(WARNING) << "Query interrupt got exception during updateLeaf "
                     << leaf->get_leaf_host().getNodeId();
      }
    }
  }

  auto node_id_eq = [&](auto const& client) {
    return client->get_leaf_host().getNodeId() == new_leaf.getNodeId();
  };
  auto leaf_itr = std::find_if(leaves_.begin(), leaves_.end(), node_id_eq);

  if (leaves_.end() != leaf_itr) {
    leaf_itr->get()->update_leaf_host(new_leaf);
    const auto cred = session_credentials_.at(session_id);
    leaf_sessions_.at(session_id)[std::distance(leaves_.begin(), leaf_itr)] =
        leaf_itr->get()->connect(cred.user, cred.passwd, cred.dbname);
  } else {
    throw std::runtime_error("LeafAggregator Update leaf failed for regular leaf " +
                             new_leaf.getNodeId());
  }
}

void LeafAggregator::connect(const Catalog_Namespace::SessionInfo& parent_session_info,
                             const std::string& user,
                             const std::string& passwd,
                             const std::string& dbname) {
  heavyai::lock_guard<heavyai::shared_mutex> write_lock(leaf_sessions_mutex_);
  std::vector<TSessionId> leaf_session_ids;
  for (const auto& leaf : leaves_) {
    leaf_session_ids.push_back(leaf->connect(user, passwd, dbname));
  }
  {
    const auto it_ok =
        leaf_sessions_.emplace(parent_session_info.get_session_id(), leaf_session_ids);
    CHECK(it_ok.second);
  }
  {
    const auto it_ok = session_credentials_.emplace(parent_session_info.get_session_id(),
                                                    Credentials{user, passwd, dbname});
    CHECK(it_ok.second);
  }
}

void LeafAggregator::disconnect(const TSessionId session) {
  heavyai::lock_guard<heavyai::shared_mutex> write_lock(leaf_sessions_mutex_);
  auto session_it = get_leaf_session_from_map(session, leaf_sessions_);
  const auto& leaf_session_ids = session_it->second;
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());
  // lets make sure we send the disconnect to all leaves regardless of failures on one
  std::exception thrown_here;
  bool failure = false;
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    const auto& leaf = leaves_[leaf_idx];
    try {
      leaf->disconnect(leaf_session_ids[leaf_idx]);
    } catch (std::exception& e) {
      failure = true;
      thrown_here = e;
    }
  }
  leaf_sessions_.erase(session);
  session_credentials_.erase(session);
  if (failure) {
    throw thrown_here;
  }
}

void LeafAggregator::switch_database(const TSessionId session,
                                     const std::string& dbname) {
  heavyai::lock_guard<heavyai::shared_mutex> write_lock(leaf_sessions_mutex_);
  auto session_it = get_leaf_session_from_map(session, leaf_sessions_);
  const auto& leaf_session_ids = session_it->second;
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    const auto& leaf = leaves_[leaf_idx];
    leaf->switch_database(leaf_session_ids[leaf_idx], dbname);
  }
  auto credential_it = session_credentials_.find(session);
  CHECK(credential_it != session_credentials_.end());
  credential_it->second.dbname = dbname;
}

void LeafAggregator::clone_session(const TSessionId session1, const TSessionId session2) {
  heavyai::lock_guard<heavyai::shared_mutex> write_lock(leaf_sessions_mutex_);

  auto session1_it = get_leaf_session_from_map(session1, leaf_sessions_);
  const auto& leaf_session1_ids = session1_it->second;
  CHECK_EQ(leaves_.size(), leaf_session1_ids.size());

  std::vector<TSessionId> leaf_session2_ids;
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    const auto& leaf = leaves_[leaf_idx];
    leaf_session2_ids.push_back(leaf->clone_session(leaf_session1_ids[leaf_idx]));
  }
  CHECK_EQ(leaves_.size(), leaf_session2_ids.size());

  {
    const auto it_ok = leaf_sessions_.emplace(session2, leaf_session2_ids);
    CHECK(it_ok.second);
  }

  {
    const auto cred1_it = session_credentials_.find(session1);
    CHECK(cred1_it != session_credentials_.end());
    const auto it_ok = session_credentials_.emplace(session2, cred1_it->second);
    CHECK(it_ok.second);
  }
}

void LeafAggregator::interrupt(const TSessionId query_session,
                               const TSessionId interrupt_session) {
  const auto leaf_session_ids = getClientSessionIds(query_session);
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    const auto& leaf = leaves_[leaf_idx];
    leaf->interrupt(query_session, leaf_session_ids[leaf_idx]);
  }
}

void LeafAggregator::set_execution_mode(const TSessionId session,
                                        const TExecuteMode::type mode) {
  const auto leaf_session_ids = getClientSessionIds(session);
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    const auto& leaf = leaves_[leaf_idx];
    leaf->set_execution_mode(leaf_session_ids[leaf_idx], mode);
  }
}

size_t LeafAggregator::leafCount() const {
  return leaves_.size();
}

void LeafAggregator::clear_leaf_cpu_memory(const TSessionId session) {
  const auto leaf_session_ids = getClientSessionIds(session);
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    const auto& leaf = leaves_[leaf_idx];
    leaf->clear_cpu_memory(leaf_session_ids[leaf_idx]);
  }
}

void LeafAggregator::clear_leaf_gpu_memory(const TSessionId session) {
  const auto leaf_session_ids = getClientSessionIds(session);
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    const auto& leaf = leaves_[leaf_idx];
    leaf->clear_gpu_memory(leaf_session_ids[leaf_idx]);
  }
}

void LeafAggregator::set_cur_session(const TSessionId parent_session,
                                     const std::string& start_time_str,
                                     const std::string& label,
                                     bool for_running_query_kernel) {
  // we currently use this for register session info for distributed import task
  // for regular SELECT query, we use 'execute_query_step' code path
  // where it registers the query step as "RUNNING_QUERY_KERNEL"
  // but for the future usage, we pass a param that indicates
  // whether this request is for SELECT query or IMPORT task
  const auto leaf_session_ids = getClientSessionIds(parent_session);
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    const auto& leaf = leaves_[leaf_idx];
    leaf->set_cur_session(parent_session,
                          leaf_session_ids[leaf_idx],
                          start_time_str,
                          label,
                          for_running_query_kernel);
  }
}

void LeafAggregator::invalidate_cur_session(const TSessionId parent_session,
                                            const std::string& start_time_str,
                                            const std::string& label,
                                            bool for_running_query_kernel) {
  const auto leaf_session_ids = getClientSessionIds(parent_session);
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    const auto& leaf = leaves_[leaf_idx];
    leaf->invalidate_cur_session(parent_session,
                                 leaf_session_ids[leaf_idx],
                                 start_time_str,
                                 label,
                                 for_running_query_kernel);
  }
}

std::vector<TServerStatus> LeafAggregator::getLeafStatus(TSessionId session) {
  // tolerate invalid session ID
  std::vector<TSessionId> leaf_session_ids;
  if (session != INVALID_SESSION_ID) {
    leaf_session_ids = getClientSessionIds(session);
    CHECK_EQ(leaves_.size(), leaf_session_ids.size());
  } else {
    leaf_session_ids.resize(leaves_.size(), INVALID_SESSION_ID);
  }
  std::vector<std::future<std::vector<TServerStatus>>> leaf_futures;
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    leaf_futures.emplace_back(
        std::async(std::launch::async, [leaf_idx, &leaf_session_ids, this] {
          const auto& leaf = leaves_[leaf_idx];
          std::vector<TServerStatus> leaf_data =
              leaf->get_leaf_status(leaf_session_ids[leaf_idx]);
          return leaf_data;
        }));
  }
  for (auto& leaf_future : leaf_futures) {
    leaf_future.wait();
  }
  std::vector<TServerStatus> results;
  for (auto& leaf_future : leaf_futures) {
    auto leafStatus = leaf_future.get();
    results.insert(results.end(), leafStatus.begin(), leafStatus.end());
  }
  return results;
}

std::vector<std::vector<TTableMeta>> LeafAggregator::get_leaf_tables_meta(
    TSessionId session) {
  const auto leaf_session_ids = getClientSessionIds(session);
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());
  std::vector<std::future<std::vector<TTableMeta>>> leaf_futures;
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    leaf_futures.emplace_back(
        std::async(std::launch::async, [leaf_idx, &leaf_session_ids, this] {
          const auto& leaf = leaves_[leaf_idx];
          std::vector<TTableMeta> leaf_data =
              leaf->get_leaf_tables_meta(leaf_session_ids[leaf_idx]);
          return leaf_data;
        }));
  }
  for (auto& leaf_future : leaf_futures) {
    leaf_future.wait();
  }
  std::vector<std::vector<TTableMeta>> results;
  for (auto& leaf_future : leaf_futures) {
    auto leafMetadata = leaf_future.get();
    results.push_back(leafMetadata);
  }
  return results;
}

TTableDetails LeafAggregator::get_specific_leaf_table_details(size_t leaf_indx,
                                                              TSessionId session,
                                                              std::string table_name) {
  const auto leaf_session_ids = getClientSessionIds(session);
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());
  TTableDetails leaf_data =
      leaves_[leaf_indx]->get_leaf_table_details(leaf_session_ids[leaf_indx], table_name);
  return leaf_data;
}

std::vector<TNodeMemoryInfo> LeafAggregator::getLeafMemoryInfo(
    TSessionId session,
    Data_Namespace::MemoryLevel memory_level) {
  const auto leaf_session_ids = getClientSessionIds(session);
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());

  std::vector<TNodeMemoryInfo> results;
  std::vector<std::future<std::vector<TNodeMemoryInfo>>> leaf_futures;
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    leaf_futures.emplace_back(
        std::async(std::launch::async, [leaf_idx, &leaf_session_ids, memory_level, this] {
          const auto& leaf = leaves_[leaf_idx];
          return leaf->get_Leaf_memory(leaf_session_ids[leaf_idx], memory_level);
        }));
  }

  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    leaf_futures[leaf_idx].wait();
    auto nodeSummary = leaf_futures[leaf_idx].get();
    results.insert(results.end(), nodeSummary.begin(), nodeSummary.end());
  }

  return results;
}

TClusterHardwareInfo LeafAggregator::getHardwareInfo(TSessionId session) {
  const auto leaf_session_ids = getClientSessionIds(session);
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());

  TClusterHardwareInfo result;
  std::vector<std::future<TClusterHardwareInfo>> leaf_futures;
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    leaf_futures.emplace_back(
        std::async(std::launch::async, [leaf_idx, &leaf_session_ids, this] {
          const auto& leaf = leaves_[leaf_idx];
          return leaf->get_hardware_info(leaf_session_ids[leaf_idx]);
        }));
  }

  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    leaf_futures[leaf_idx].wait();
    auto nodeInfo = leaf_futures[leaf_idx].get();
    result.hardware_info.insert(result.hardware_info.end(),
                                nodeInfo.hardware_info.begin(),
                                nodeInfo.hardware_info.end());
  }

  return result;
}

void LeafAggregator::broadcastResultSet(
    const ResultSet* result_set,
    const int64_t subquery_id,
    const bool is_final_subquery_result,
    const TRowDescriptor& row_desc,
    const std::vector<TPendingQuery>& pending_queries) const {
  CHECK_EQ(leaves_.size(), pending_queries.size());

  TSerializedRows serialized_result_set;
  result_set->serialize(serialized_result_set);

  std::vector<std::future<void>> leaf_futures;
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    leaf_futures.emplace_back(
        std::async(std::launch::async,
                   [&pending_queries,
                    &row_desc,
                    &serialized_result_set,
                    &subquery_id,
                    &is_final_subquery_result,
                    leaf_idx,
                    this] {
                     const auto& leaf = leaves_[leaf_idx];
                     const auto query_id = pending_queries[leaf_idx].id;
                     leaf->broadcast_serialized_rows(serialized_result_set,
                                                     row_desc,
                                                     query_id,
                                                     subquery_id,
                                                     is_final_subquery_result);
                   }));
  }
  for (auto& leaf_future : leaf_futures) {
    leaf_future.wait();
  }
  for (auto& leaf_future : leaf_futures) {
    leaf_future.get();
  }
}

std::vector<TSessionId> LeafAggregator::getClientSessionIds(const TSessionId& sessionId) {
  heavyai::shared_lock<heavyai::shared_mutex> read_lock(leaf_sessions_mutex_);
  auto session_it = get_leaf_session_from_map(sessionId, leaf_sessions_);
  return session_it->second;
}

LeafAggregator::Credentials LeafAggregator::getSessionCredentials(
    const Catalog_Namespace::SessionInfo& parent_session_info) {
  heavyai::shared_lock<heavyai::shared_mutex> read_lock(leaf_sessions_mutex_);
  auto session_it = session_credentials_.find(parent_session_info.get_session_id());
  if (session_it == session_credentials_.end()) {
    TDBException ex;
    ex.error_msg = "Session not valid.";
    LOG(ERROR) << ex.error_msg;
    throw ex;
  }
  return session_it->second;
}

void LeafAggregator::set_license_key_leaf(const std::string& key,
                                          const std::string& nonce) {
  std::vector<std::future<void>> leaf_futures;
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    leaf_futures.emplace_back(
        std::async(std::launch::async, [key, nonce, leaf_idx, this] {
          const auto& leaf = leaves_[leaf_idx];
          leaf->set_license_key(key, nonce);
        }));
  }
  for (auto& leaf_future : leaf_futures) {
    leaf_future.wait();
  }
}

std::vector<size_t> LeafAggregator::query_get_outer_fragment_counts(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    std::string& sql_query) {
  const auto leaf_session_ids = getClientSessionIds(parent_session_info);
  CHECK_EQ(leaves_.size(), leaf_session_ids.size());
  std::vector<std::future<size_t>> leaf_futures;
  for (size_t leaf_idx = 0; leaf_idx < leaves_.size(); ++leaf_idx) {
    leaf_futures.emplace_back(
        std::async(std::launch::async, [leaf_idx, &leaf_session_ids, &sql_query, this] {
          const auto& leaf = leaves_[leaf_idx];
          size_t count =
              leaf->query_get_outer_fragment_count(leaf_session_ids[leaf_idx], sql_query);
          return count;
        }));
  }
  for (auto& leaf_future : leaf_futures) {
    leaf_future.wait();
  }
  std::vector<size_t> results;
  for (auto& leaf_future : leaf_futures) {
    auto count = leaf_future.get();
    results.push_back(count);
  }
  return results;
}

// For testing purposes only
void LeafAggregator::setLeafClient(
    size_t index,
    std::unique_ptr<PersistentLeafClient> client,
    std::unique_ptr<PersistentLeafClient> client_no_timeout) {
  leaves_[index] = std::move(client);
  leaves_no_timeout_[index] = std::move(client_no_timeout);
}
