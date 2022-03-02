/**
 * Copyright 2020 OmniSci, Inc
 */

#include "DistributedHandler.h"

#include <boost/core/null_deleter.hpp>

#include "gen-cpp/CalciteServer.h"
#include "gen-cpp/serialized_result_set_types.h"

#include "Catalog/DdlCommandExecutor.h"
#include "Fragmenter/InsertDataLoader.h"
#include "Parser/ParserNode.h"
#include "QueryEngine/ErrorHandling.h"
#include "QueryEngine/PendingExecutionClosure.h"
#include "QueryEngine/ThriftSerializers.h"

#if defined(HAVE_DISTRIBUTED_5_0)
#include "Distributed/ee/Cluster.h"
#endif

extern bool g_enable_system_tables;

namespace {

#ifdef MAPD_EDITION_EE
TQueryResult aggregate_execution_times(
    const std::map<size_t, TQueryResult>& all_results) {
  TQueryResult aggregated_result;
  aggregated_result.execution_time_ms = 0;
  aggregated_result.total_time_ms = 0;

  for (const auto& result : all_results) {
    CHECK(result.second.row_set.rows.empty() && result.second.row_set.columns.empty());
    aggregated_result.execution_time_ms =
        std::max(aggregated_result.execution_time_ms, result.second.execution_time_ms);
    aggregated_result.total_time_ms =
        std::max(aggregated_result.total_time_ms, result.second.total_time_ms);
  }
  return aggregated_result;
}

TQueryResult aggregate_result_union(const std::map<size_t, TQueryResult>& all_results) {
  CHECK(!all_results.empty());
  const auto& first_leaf_row_desc = all_results.begin()->second.row_set.row_desc;
  const auto column_count = first_leaf_row_desc.size();
  CHECK_GT(column_count, static_cast<size_t>(0));

  TQueryResult aggregated_result;
  aggregated_result.execution_time_ms = 0;
  aggregated_result.total_time_ms = 0;

  auto& aggregated_row_desc = aggregated_result.row_set.row_desc;
  TColumnType column_type;
  column_type.col_name = "leaf_index";
  column_type.col_type.type = TDatumType::type::BIGINT;
  aggregated_row_desc.emplace_back(column_type);
  aggregated_row_desc.insert(
      aggregated_row_desc.end(), first_leaf_row_desc.begin(), first_leaf_row_desc.end());

  // All code paths that call this function are expected to use columnar result layout.
  // Support for row result layout can be added if needed.
  aggregated_result.row_set.is_columnar = true;
  aggregated_result.row_set.columns.resize(column_count + 1);  // +1 for leaf index column

  for (const auto& result : all_results) {
    const auto& [leaf_index, query_result] = result;
    CHECK(query_result.row_set.is_columnar);
    CHECK_EQ(column_count, query_result.row_set.row_desc.size());
    CHECK(first_leaf_row_desc == query_result.row_set.row_desc);
    CHECK_EQ(column_count, query_result.row_set.columns.size());

    auto entries_count = query_result.row_set.columns[0].nulls.size();
    auto& leaf_index_col = aggregated_result.row_set.columns[0];
    leaf_index_col.data.int_col.insert(
        leaf_index_col.data.int_col.end(), entries_count, leaf_index);
    leaf_index_col.nulls.insert(leaf_index_col.nulls.end(), entries_count, false);
    for (size_t i = 0; i < query_result.row_set.columns.size(); i++) {
      auto& aggregated_column = aggregated_result.row_set.columns[i + 1];
      auto& leaf_column = query_result.row_set.columns[i];
      CHECK_EQ(entries_count, leaf_column.nulls.size());

      // Column data vector should be set for only one data type
      size_t populated_column_size{0};
      if (!leaf_column.data.int_col.empty()) {
        CHECK_EQ(populated_column_size, static_cast<size_t>(0));
        aggregated_column.data.int_col.insert(aggregated_column.data.int_col.end(),
                                              leaf_column.data.int_col.begin(),
                                              leaf_column.data.int_col.end());
        populated_column_size = leaf_column.data.int_col.size();
      }

      if (!leaf_column.data.real_col.empty()) {
        CHECK_EQ(populated_column_size, static_cast<size_t>(0));
        aggregated_column.data.real_col.insert(aggregated_column.data.real_col.end(),
                                               leaf_column.data.real_col.begin(),
                                               leaf_column.data.real_col.end());
        populated_column_size = leaf_column.data.real_col.size();
      }

      if (!leaf_column.data.str_col.empty()) {
        CHECK_EQ(populated_column_size, static_cast<size_t>(0));
        aggregated_column.data.str_col.insert(aggregated_column.data.str_col.end(),
                                              leaf_column.data.str_col.begin(),
                                              leaf_column.data.str_col.end());
        populated_column_size = leaf_column.data.str_col.size();
      }

      if (!leaf_column.data.arr_col.empty()) {
        CHECK_EQ(populated_column_size, static_cast<size_t>(0));
        aggregated_column.data.arr_col.insert(aggregated_column.data.arr_col.end(),
                                              leaf_column.data.arr_col.begin(),
                                              leaf_column.data.arr_col.end());
        populated_column_size = leaf_column.data.arr_col.size();
      }

      if (!leaf_column.nulls.empty()) {
        CHECK_EQ(populated_column_size, leaf_column.nulls.size());
        aggregated_column.nulls.insert(aggregated_column.nulls.end(),
                                       leaf_column.nulls.begin(),
                                       leaf_column.nulls.end());
      } else {
        CHECK_EQ(populated_column_size, static_cast<size_t>(0));
      }
    }
    aggregated_result.execution_time_ms =
        std::max(aggregated_result.execution_time_ms, query_result.execution_time_ms);
    aggregated_result.total_time_ms =
        std::max(aggregated_result.total_time_ms, query_result.total_time_ms);
  }
  return aggregated_result;
}

std::vector<TColumnRange> column_ranges_to_thrift(
    const AggregatedColRange& column_ranges) {
  std::vector<TColumnRange> thrift_column_ranges;
  const auto& column_ranges_map = column_ranges.asMap();
  for (const auto& kv : column_ranges_map) {
    TColumnRange thrift_column_range;
    thrift_column_range.col_id = kv.first.col_id;
    thrift_column_range.table_id = kv.first.table_id;
    const auto& expr_range = kv.second;
    switch (expr_range.getType()) {
      case ExpressionRangeType::Integer:
        thrift_column_range.type = TExpressionRangeType::INTEGER;
        thrift_column_range.int_min = expr_range.getIntMin();
        thrift_column_range.int_max = expr_range.getIntMax();
        thrift_column_range.bucket = expr_range.getBucket();
        thrift_column_range.has_nulls = expr_range.hasNulls();
        break;
      case ExpressionRangeType::Float:
      case ExpressionRangeType::Double:
        thrift_column_range.type = expr_range.getType() == ExpressionRangeType::Float
                                       ? TExpressionRangeType::FLOAT
                                       : TExpressionRangeType::DOUBLE;
        thrift_column_range.fp_min = expr_range.getFpMin();
        thrift_column_range.fp_max = expr_range.getFpMax();
        thrift_column_range.has_nulls = expr_range.hasNulls();
        break;
      case ExpressionRangeType::Invalid:
        thrift_column_range.type = TExpressionRangeType::INVALID;
        break;
      default:
        CHECK(false);
    }
    thrift_column_ranges.push_back(thrift_column_range);
  }
  return thrift_column_ranges;
}

std::vector<TDictionaryGeneration> string_dictionary_generations_to_thrift(
    const StringDictionaryGenerations& dictionary_generations) {
  std::vector<TDictionaryGeneration> thrift_dictionary_generations;
  for (const auto& kv : dictionary_generations.asMap()) {
    TDictionaryGeneration thrift_dictionary_generation;
    thrift_dictionary_generation.dict_id = kv.first;
    thrift_dictionary_generation.entry_count = kv.second;
    thrift_dictionary_generations.push_back(thrift_dictionary_generation);
  }
  return thrift_dictionary_generations;
}

std::vector<TTableGeneration> table_generations_to_thrift(
    const TableGenerations& table_generations) {
  std::vector<TTableGeneration> thrift_table_generations;
  for (const auto& kv : table_generations.asMap()) {
    TTableGeneration table_generation;
    table_generation.table_id = kv.first;
    table_generation.start_rowid = kv.second.start_rowid;
    table_generation.tuple_count = kv.second.tuple_count;
    thrift_table_generations.push_back(table_generation);
  }
  return thrift_table_generations;
}
#else
void throw_distributed_disabled() {
  throw std::runtime_error(
      "Distributed mode is only available in the Enterprise Edition.");
}
#endif  // MAPD_EDITION_EE

}  // namespace

void convert_to_distributed_insert_data(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    Fragmenter_Namespace::InsertData& src_data,
    TInsertData& dst_data) {
  auto& cat = parent_session_info.getCatalog();
  dst_data.db_id = src_data.databaseId;
  dst_data.table_id = src_data.tableId;
  dst_data.num_rows = src_data.numRows;
  dst_data.column_ids = src_data.columnIds;
  dst_data.is_default = src_data.is_default;

  int num_cols = dst_data.column_ids.size();

  for (int idx = 0; idx < num_cols; idx++) {
    auto columnId = dst_data.column_ids[idx];
    DataBlockPtr& src_block = src_data.data[idx];
    {
      TDataBlockPtr block;
      dst_data.data.push_back(block);
    }
    TDataBlockPtr& dst_block = dst_data.data[idx];
    const ColumnDescriptor* cd = cat.getMetadataForColumn(dst_data.table_id, columnId);
    if (cd->columnType.is_geometry() ||
        (cd->columnType.is_string() &&
         cd->columnType.get_compression() == kENCODING_NONE)) {
      dst_block.__isset.var_len_data = true;
      for (auto& str : *src_block.stringsPtr) {
        TVarLen varlen;
        varlen.is_null = false;
        varlen.payload = str;
        dst_block.var_len_data.push_back(varlen);
      }
    } else if (cd->columnType.is_array()) {
      dst_block.__isset.var_len_data = true;
      for (ArrayDatum& arrayDatum : *src_block.arraysPtr) {
        TVarLen varlen;
        if (arrayDatum.is_null) {
          varlen.is_null = true;
        } else {
          varlen.is_null = false;
          varlen.payload = std::string(reinterpret_cast<const char*>(arrayDatum.pointer),
                                       arrayDatum.length);
        }
        dst_block.var_len_data.push_back(varlen);
      }
    } else {
      auto size = cd->columnType.get_logical_size();

      if (cd->columnType.is_string() &&
          cd->columnType.get_compression() == kENCODING_DICT) {
        size = cd->columnType.get_size();
      }

      int64_t data_rows = dst_data.is_default[idx] ? 1 : dst_data.num_rows;
      dst_block.__set_fixed_len_data(std::string(
          reinterpret_cast<const char*>(src_block.numbersPtr), data_rows * size));
    }
  }
}

namespace {

void copy_insert_chunks_to_thrift(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const Fragmenter_Namespace::InsertChunks& insert_chunks,
    TInsertChunks& thrift_insert_chunks) {
  auto& cat = parent_session_info.getCatalog();
  auto columns =
      cat.getAllColumnMetadataForTable(insert_chunks.table_id, false, false, true);

  thrift_insert_chunks.table_id = insert_chunks.table_id;
  thrift_insert_chunks.db_id = insert_chunks.db_id;
  thrift_insert_chunks.valid_indices.resize(insert_chunks.valid_row_indices.size());
  std::copy(insert_chunks.valid_row_indices.begin(),
            insert_chunks.valid_row_indices.end(),
            thrift_insert_chunks.valid_indices.begin());
  thrift_insert_chunks.data.resize(columns.size());

  std::optional<size_t> num_rows;
  auto thrift_data_it = thrift_insert_chunks.data.begin();
  for (const auto col_desc : columns) {
    const auto& chunk = shared::get_from_map(insert_chunks.chunks, col_desc->columnId);
    auto data_buffer = chunk->getBuffer();
    CHECK(data_buffer);

    thrift_data_it->data_buffer.resize(data_buffer->size());
    data_buffer->read(reinterpret_cast<int8_t*>(thrift_data_it->data_buffer.data()),
                      data_buffer->size());
    thrift_data_it->__isset.data_buffer = true;

    CHECK(data_buffer->hasEncoder());
    const auto num_rows_in_data_buffer = data_buffer->getEncoder()->getNumElems();
    if (!num_rows.has_value()) {
      num_rows = num_rows_in_data_buffer;
    } else {
      CHECK_EQ(num_rows.value(), num_rows_in_data_buffer);
    }

    if (col_desc->columnType.is_varlen_indeed()) {
      auto index_buffer = chunk->getIndexBuf();
      CHECK(index_buffer);
      thrift_data_it->index_buffer.resize(index_buffer->size());
      index_buffer->read(reinterpret_cast<int8_t*>(thrift_data_it->index_buffer.data()),
                         index_buffer->size());
      thrift_data_it->__isset.index_buffer = true;
    }

    thrift_data_it++;
  }
  CHECK(num_rows.has_value());
  thrift_insert_chunks.num_rows = num_rows.value();
}

void insert_chunks_to_leaf(const Catalog_Namespace::SessionInfo& parent_session_info,
                           const size_t leaf_idx,
                           const Fragmenter_Namespace::InsertChunks& insert_chunks,
                           LeafAggregator* leaf_aggregator) {
  CHECK(leaf_aggregator);
  TInsertChunks thrift_insert_chunks;
  copy_insert_chunks_to_thrift(parent_session_info, insert_chunks, thrift_insert_chunks);

  const auto td =
      parent_session_info.getCatalog().getMetadataForTable(insert_chunks.table_id);

  if (table_is_replicated(td)) {
    int leaf_count = leaf_aggregator->leafCount();
    for (int leaf = 0; leaf < leaf_count; leaf++) {
      leaf_aggregator->insertChunksToLeaf(
          parent_session_info, leaf, thrift_insert_chunks);
    }
  } else {
    leaf_aggregator->insertChunksToLeaf(
        parent_session_info, leaf_idx, thrift_insert_chunks);
  }
}

void insert_data_to_leaf(const Catalog_Namespace::SessionInfo& parent_session_info,
                         const size_t leaf_idx,
                         Fragmenter_Namespace::InsertData& insert_data,
                         LeafAggregator* leaf_aggregator) {
  CHECK(leaf_aggregator);
  TInsertData dst_data;
  convert_to_distributed_insert_data(parent_session_info, insert_data, dst_data);

  const auto td =
      parent_session_info.getCatalog().getMetadataForTable(insert_data.tableId);

  if (table_is_replicated(td)) {
    int leaf_count = leaf_aggregator->leafCount();
    for (int leaf = 0; leaf < leaf_count; leaf++) {
      leaf_aggregator->insertDataToLeaf(parent_session_info, leaf, dst_data);
    }
  } else {
    leaf_aggregator->insertDataToLeaf(parent_session_info, leaf_idx, dst_data);
  }
}

void rollback_leaves(const Catalog_Namespace::SessionInfo& parent_session_info,
                     int table_id,
                     LeafAggregator* leaf_aggregator) {
  auto& catalog = parent_session_info.getCatalog();
  auto db_id = catalog.getDatabaseId();
  auto table_epochs =
      leaf_aggregator->getLeafTableEpochs(parent_session_info, db_id, table_id);
  leaf_aggregator->setLeafTableEpochs(parent_session_info, db_id, table_epochs);
}

}  // namespace

void MapDAggHandler::cluster_execute(TQueryResult& _return,
                                     query_state::QueryStateProxy query_state_proxy,
                                     const std::string& query_str,
                                     const bool column_format,
                                     const std::string& nonce,
                                     const int32_t first_n,
                                     const int32_t at_most_n,
                                     const SystemParameters& system_parameters) {
#ifdef MAPD_EDITION_EE

#if defined(HAVE_DISTRIBUTED_5_0)
  if (nullptr != Distributed::Cluster::instance() &&
      Distributed::Cluster::instance()->started()) {
    if (!Distributed::Cluster::instance()->checkAllLeaves()) {
      throw std::runtime_error("Failed to check all leaves ");
    }
  }
#endif

  auto const session_ptr = query_state_proxy.getQueryState().getConstSessionInfo();
  std::string query_session = session_ptr->get_session_id();
  auto query_start_time_str = query_state_proxy.getQueryState().getQuerySubmittedTime();
  bool allow_runtime_query_interrupt =
      g_enable_runtime_query_interrupt && !query_session.empty();
  auto execute_calcite_permissable_query =
      [this, &query_state_proxy, &system_parameters, &allow_runtime_query_interrupt](
          TQueryResult& _return,
          std::shared_ptr<Catalog_Namespace::SessionInfo const> const& session_ptr,
          const std::string& query_str,
          const std::string& query_start_time_str,
          const bool acquire_locks,
          const ParserWrapper& pw,
          std::vector<std::vector<size_t>> outer_fragment_indices,
          bool allow_interrupt = false) {
        auto& leaf_aggregator = mapd_handler_->leaf_aggregator_;

        mapd_shared_lock<mapd_shared_mutex> execute_read_lock;
        if (acquire_locks) {
          execute_read_lock = mapd_shared_lock<mapd_shared_mutex>(
              *legacylockmgr::LockMgr<mapd_shared_mutex, bool>::getMutex(
                  legacylockmgr::ExecutorOuterLock, true));
        }

        TPlanResult parse_result;
        lockmgr::LockedTableDescriptors locks;
        std::tie(parse_result, locks) = mapd_handler_->parse_to_ra(
            query_state_proxy, query_str, {}, acquire_locks, system_parameters);
        const auto query_ra = parse_result.plan_result;
        ExecutionOptions eo = {false,
                               false,
                               mapd_handler_->allow_multifrag_,
                               pw.isIRExplain(),
                               mapd_handler_->allow_loop_joins_,
                               g_enable_watchdog,
                               mapd_handler_->jit_debug_,
                               false,
                               g_enable_dynamic_watchdog,
                               g_dynamic_watchdog_time_limit,
                               false,
                               false,
                               mapd_handler_->system_parameters_.gpu_input_mem_limit,
                               allow_runtime_query_interrupt,
                               g_running_query_interrupt_freq,
                               g_pending_query_interrupt_freq};
        const auto clock_begin = timer_start();
        auto executor = Executor::getExecutor(Executor::UNITARY_EXECUTOR_ID);

        const auto result = leaf_aggregator.execute(executor.get(),
                                                    *session_ptr,
                                                    query_ra,
                                                    query_str,
                                                    query_start_time_str,
                                                    eo,
                                                    pw.isUpdateDelete(),
                                                    nullptr,
                                                    outer_fragment_indices);
        _return.total_time_ms = timer_stop(clock_begin);
        _return.execution_time_ms = _return.total_time_ms - result.rs->getQueueTime();
        return result;
      };

  struct ThriftDistributedItasLeafConnector : public Parser::DistributedConnector {
   public:
    ThriftDistributedItasLeafConnector(
        DBHandler* handler,
        decltype(execute_calcite_permissable_query) execute_query)
        : mapd_handler_(handler), execute_calcite_permissable_query_(execute_query){};
    ~ThriftDistributedItasLeafConnector() override{};

    size_t getOuterFragmentCount(query_state::QueryStateProxy query_state_proxy,
                                 std::string& sql_query_string) override {
      auto const session_ptr = query_state_proxy.getQueryState().getConstSessionInfo();
      current_query_ = sql_query_string;
      outer_fragment_counts_ =
          mapd_handler_->leaf_aggregator_.query_get_outer_fragment_counts(
              *session_ptr, sql_query_string);

      size_t count = 0;
      for (auto leaf_count : outer_fragment_counts_) {
        count += leaf_count;
      }

      return count;
    }

    std::pair<size_t, size_t> getLeafFragmentIndex(size_t index) {
      size_t leaf_index = 0;
      size_t count = 0;
      for (; leaf_index < outer_fragment_counts_.size(); leaf_index++) {
        auto local_count = outer_fragment_counts_[leaf_index];

        if (index < local_count) {
          return {leaf_index, index};
        }

        index -= local_count;
        count += local_count;
      }

      return {0, count};
    }

    std::vector<AggregatedResult> query(query_state::QueryStateProxy query_state_proxy,
                                        std::string& sql_query_string,
                                        std::vector<size_t> outer_frag_indices,
                                        bool allow_interrupt) override {
      CHECK(sql_query_string == current_query_);
      auto const session_ptr = query_state_proxy.getQueryState().getConstSessionInfo();
      TQueryResult result;
      ParserWrapper pw{sql_query_string};

      std::vector<std::vector<size_t>> leaf_outer_fragment_indices;
      if (!outer_frag_indices.empty()) {
        for (auto count : outer_fragment_counts_) {
          leaf_outer_fragment_indices.push_back({count});
        }

        for (auto idx : outer_frag_indices) {
          auto leaf_idx = getLeafFragmentIndex(idx);
          if (leaf_idx.first < leaf_outer_fragment_indices.size()) {
            leaf_outer_fragment_indices[leaf_idx.first].push_back(leaf_idx.second);
          }
        }
      }

      return {execute_calcite_permissable_query_(
          result,
          session_ptr,
          sql_query_string,
          query_state_proxy.getQueryState().getQuerySubmittedTime(),
          false,
          pw,
          leaf_outer_fragment_indices,
          allow_interrupt)};
    }
    size_t leafCount() override { return mapd_handler_->leaf_aggregator_.leafCount(); }
    void insertDataToLeaf(const Catalog_Namespace::SessionInfo& parent_session_info,
                          const size_t leaf_idx,
                          Fragmenter_Namespace::InsertData& insert_data) override {
      insert_data_to_leaf(
          parent_session_info, leaf_idx, insert_data, &mapd_handler_->leaf_aggregator_);
    }

    void insertChunksToLeaf(
        const Catalog_Namespace::SessionInfo& parent_session_info,
        const size_t leaf_idx,
        const Fragmenter_Namespace::InsertChunks& insert_chunks) override {
      UNREACHABLE() << "unimplemented";
    }

    void checkpoint(const Catalog_Namespace::SessionInfo& parent_session_info,
                    int table_id) override {
      mapd_handler_->leaf_aggregator_.checkpointLeaves(parent_session_info, table_id);
    }

    void rollback(const Catalog_Namespace::SessionInfo& parent_session_info,
                  int table_id) override {
      rollback_leaves(parent_session_info, table_id, &mapd_handler_->leaf_aggregator_);
    }

   private:
    DBHandler* mapd_handler_;
    decltype(execute_calcite_permissable_query) execute_calcite_permissable_query_;
    std::string current_query_;
    std::vector<size_t> outer_fragment_counts_;
  };

  // used locally to execute sql and convert the ExecutionResult to a TQueryResult
  auto local_execute_and_return = [this,
                                   query_state_proxy,
                                   &query_str,
                                   column_format,
                                   &session_ptr,
                                   first_n,
                                   at_most_n]() {
    ExecutionResult result;
    lockmgr::LockedTableDescriptors locks;
    mapd_handler_->sql_execute_impl(result,
                                    query_state_proxy,
                                    column_format,
                                    session_ptr->get_executor_device_type(),
                                    first_n,
                                    at_most_n,
                                    /*use_calcite=*/true,
                                    locks);
    TQueryResult ret;
    DBHandler::convertData(
        ret, result, query_state_proxy, query_str, column_format, first_n, at_most_n);
    return ret;
  };

  ParserWrapper pw{query_str};
  auto& leaf_aggregator = mapd_handler_->leaf_aggregator_;

  if (!pw.isCalcitePathPermissable(true)) {
    auto& cat = session_ptr->getCatalog();
    dbhandler::check_not_info_schema_db(cat.name());
  }

  if (pw.isCalcitePathPermissable() && !pw.is_itas && !pw.is_ctas &&
      pw.getDMLType() != ParserWrapper::DMLType::Insert) {
    if (pw.isCalciteExplain()) {
      const auto query_ra =
          mapd_handler_
              ->parse_to_ra(query_state_proxy, query_str, {}, false, system_parameters)
              .first.plan_result;
      // return the ra as the result
      DBHandler::convertExplain(_return, ResultSet(query_ra), true);
      return;
    } else if (pw.isPlanExplain()) {
      const auto query_ra =
          mapd_handler_
              ->parse_to_ra(query_state_proxy, query_str, {}, false, system_parameters)
              .first.plan_result;
      auto& cat = session_ptr->getCatalog();
      auto executor = Executor::getExecutor(Executor::UNITARY_EXECUTOR_ID);
      RelAlgExecutor ra_executor(executor.get(), cat, query_ra);
      auto result = ra_executor.executeRelAlgQuery(CompilationOptions::defaults(),
                                                   ExecutionOptions::defaults(),
                                                   /*just_explain_plan=*/true,
                                                   nullptr);
      DBHandler::convertExplain(_return, *result.getDataPtr(), true);
      return;

    } else if (pw.is_copy_to) {
      const auto& cat = session_ptr->getCatalog();
      auto calcite_mgr = cat.getCalciteMgr();
      const auto calciteQueryParsingOption =
          calcite_mgr->getCalciteQueryParsingOption(true, false, true);
      const auto calciteOptimizationOption =
          calcite_mgr->getCalciteOptimizationOption(false, g_enable_watchdog, {});
      const auto query_ra = calcite_mgr
                                ->process(query_state_proxy,
                                          pg_shim(query_str),
                                          calciteQueryParsingOption,
                                          calciteOptimizationOption)
                                .plan_result;
      std::unique_ptr<Parser::Stmt> stmt =
          Parser::create_stmt_for_query(query_str, *session_ptr);
      Parser::ExportQueryStmt* export_stmt =
          dynamic_cast<Parser::ExportQueryStmt*>(stmt.get());
      CHECK(export_stmt);

      // A leaf flow lock is acquired here in order to ensure that leaf requests that are
      // happening as part of the export query are not interspersed with requests from
      // other queries.
      mapd_unique_lock<mapd_shared_mutex> leaf_flow_lock(leafFlowMutex_);
      // using thrift distributed leafs connector
      ThriftDistributedItasLeafConnector connector(mapd_handler_,
                                                   execute_calcite_permissable_query);
      export_stmt->leafs_connector_ = &connector;
      const auto clock_begin = timer_start();
      export_stmt->execute(*session_ptr);
      _return.total_time_ms += timer_stop(clock_begin);
      _return.execution_time_ms = _return.total_time_ms;
      return;

    } else if (pw.is_copy) {
      // dont stop on validate or else we will not see the issues
      {
        // we need the flow lock here to confirm we are consistency checking on
        // a 'completed' system ie no indispersed DDL in flight
        mapd_unique_lock<mapd_shared_mutex> leafFlowLock(leafFlowMutex_);
        leaf_aggregator.leafCatalogConsistencyCheck(*session_ptr);
      }
      _return = local_execute_and_return();
      return;

    } else if (pw.is_validate) {
      mapd_unique_lock<mapd_shared_mutex> leafFlowLock(leafFlowMutex_);
      _return = local_execute_and_return();
      return;

    } else if (pw.isDdl()) {
      const auto query_ra =
          mapd_handler_
              ->parse_to_ra(query_state_proxy, query_str, {}, false, system_parameters)
              .first.plan_result;
      auto execution_details =
          DdlCommandExecutor(query_ra, session_ptr).getDistributedExecutionDetails();
      std::map<size_t, TQueryResult> results;
      if (execution_details.execution_location == ExecutionLocation::ALL_NODES) {
        // need to guarantee order here so commands dont get interspersed at leaves
        mapd_unique_lock<mapd_shared_mutex> leafFlowLock(leafFlowMutex_);
        results = leaf_aggregator.forwardQueryToLeaves(*session_ptr, query_str);
        mapd_handler_->executeDdl(_return, query_ra, session_ptr);
        results.insert({-1, _return});
      }
      if (execution_details.execution_location == ExecutionLocation::LEAVES_ONLY) {
        // need to guarantee order here so commands dont get interspersed at leaves
        mapd_unique_lock<mapd_shared_mutex> leafFlowLock(leafFlowMutex_);
        results = leaf_aggregator.forwardQueryToLeaves(*session_ptr, query_str);
      }
      if (execution_details.execution_location == ExecutionLocation::AGGREGATOR_ONLY) {
        mapd_handler_->executeDdl(_return, query_ra, session_ptr);
        results.insert({-1, _return});
      }
      if (execution_details.aggregation_type == AggregationType::UNION) {
        _return = aggregate_result_union(results);
      }
      return;
    }

    std::unique_ptr<AggregatedResult> result{nullptr};
    auto executor = Executor::getExecutor(Executor::UNITARY_EXECUTOR_ID).get();

    // TODO(Misiu): Refactor this into a separate method.  Not done at time of
    // implementation because it depends on local lambdas which will also need to be
    // refactored.
    const auto& cat = session_ptr->getCatalog();
    if (cat.name() == shared::kInfoSchemaDbName) {
      // If we are scanning the dashboards system table then we need to execute the query
      // on the aggregator since that is the only place that the dashboards table lives.
      const auto query_ra =
          mapd_handler_
              ->parse_to_ra(query_state_proxy, query_str, {}, false, system_parameters)
              .first.plan_result;
      RelAlgExecutor ra_executor(executor, cat, query_ra);
      bool is_dashboards_query = false;
      auto physical_table_ids = ra_executor.getPhysicalTableIds();
      for (auto table_id : physical_table_ids) {
        // TODO: Logic is similar to that in DBHandler. Move to shared function.
        auto td = cat.getMetadataForTable(table_id, false);
        CHECK(td);
        if (td->is_system_table &&
            td->tableName == Catalog_Namespace::DASHBOARDS_SYS_TABLE_NAME) {
          is_dashboards_query = true;
        }
      }
      if (is_dashboards_query) {
        if (physical_table_ids.size() != 1) {
          throw std::runtime_error(
              "Queries involving the 'dashboards' system table with other tables is not "
              "yet supported in distributed mode.");
        }
        _return = local_execute_and_return();
        return;
      }
    }

    {
      // TODO(adb): Use database locking to ensure atomicity across concurrent distributed
      // operations
      if (allow_runtime_query_interrupt) {
        // we enroll this query session to agg node's session map and then
        // pass this query to leaf aggregator, and then to each leaf
        // we first enroll this query as "PENDING_QUEUE" status
        // after acquiring necessary locks in leaf_aggregator, this query
        // now becomes the running state
        // note that in agg_node, unitary executor handles all query interrupts
        // but this executor do not execute this SELECT query and just pass
        // the query state to leaves
        // and we can separate kernel-time and non-kernel time interrupt
        // depending on a type of query (and so can find a corresponding
        // session info and call necessary handling functions)
        executor->enrollQuerySession(query_session,
                                     query_str,
                                     query_start_time_str,
                                     Executor::UNITARY_EXECUTOR_ID,
                                     QuerySessionStatus::QueryStatus::PENDING_QUEUE);
      }
      ScopeGuard clearRuntimeInterruptStatus = [&executor,
                                                &query_session,
                                                &query_start_time_str,
                                                &allow_runtime_query_interrupt] {
        if (allow_runtime_query_interrupt) {
          // cleanup running session's info
          executor->clearQuerySessionStatus(query_session, query_start_time_str);
        }
      };

      // if we reach here, we have a chance to query execution on leaves, so try to
      // get "leafFlowMutex_" lock
      // We should "only" a shared lock here as protection from DDL overlap is what
      // we are checking for
      mapd_shared_lock<mapd_shared_mutex> leafFlowLock(leafFlowMutex_);
      result = std::make_unique<AggregatedResult>(execute_calcite_permissable_query(
          _return, session_ptr, query_str, query_start_time_str, true, pw, {}));
    }
    CHECK(result);
    DBHandler::convertRows(_return,
                           query_state_proxy,
                           result->targets_meta,
                           *(result->rs),
                           column_format,
                           first_n,
                           at_most_n);
  } else if (pw.getDMLType() == ParserWrapper::DMLType::Insert && !pw.is_itas) {
    {
      mapd_unique_lock<mapd_shared_mutex> leafFlowLock(leafFlowMutex_);
      leaf_aggregator.leafCatalogConsistencyCheck(*session_ptr);
    }
    const auto query_ra =
        mapd_handler_
            ->parse_to_ra(query_state_proxy, query_str, {}, false, system_parameters)
            .first.plan_result;
    rapidjson::Document ddl_query;
    ddl_query.Parse(query_ra);
    CHECK(ddl_query.HasMember("payload"));
    CHECK(ddl_query["payload"].IsObject());
    rapidjson::Value payload = ddl_query["payload"].GetObject();
    Parser::InsertValuesStmt insert_stmt(payload);

    const auto td_with_lock =
        lockmgr::TableSchemaLockContainer<lockmgr::WriteLock>::acquireTableDescriptor(
            session_ptr->getCatalog(), *insert_stmt.get_table());
    const auto td = td_with_lock();
    CHECK(td);

    auto db_id = session_ptr->getCatalog().getDatabaseId();
    auto table_epochs =
        leaf_aggregator.getLeafTableEpochs(*session_ptr, db_id, td->tableId);
    try {
      if (td->partitions == "REPLICATED") {
        // This is just a placeholder, we need real replication.
        auto all_results = leaf_aggregator.forwardQueryToLeaves(*session_ptr, query_str);
        _return = aggregate_execution_times(all_results);
      } else {
        auto leaf_idx = insert_stmt.determineLeafIndex(
            session_ptr->getCatalog(), mapd_handler_->leaf_aggregator_.leafCount());

        _return = leaf_aggregator.forwardQueryToLeaf(*session_ptr, query_str, leaf_idx);
      }
    } catch (...) {
      leaf_aggregator.setLeafTableEpochs(*session_ptr, db_id, table_epochs);
      throw;
    }
    if (td->persistenceLevel == Data_Namespace::MemoryLevel::DISK_LEVEL) {
      leaf_aggregator.checkpointLeaves(*session_ptr, td->tableId);
    }
  } else {
    {
      // lock is required to confirm the leaf and aggr executions all happen in same order
      mapd_unique_lock<mapd_shared_mutex> leafFlowLock(leafFlowMutex_);

      std::future<TQueryResult> aggregator_future{
          std::async(std::launch::async, local_execute_and_return)};
      if (LeafAggregator::queryShouldRunOnLeaves(pw, query_str, *session_ptr)) {
        auto all_results = leaf_aggregator.forwardQueryToLeaves(*session_ptr, query_str);
        all_results.insert({-1, aggregator_future.get()});
        _return = aggregate_execution_times(all_results);
      } else {
        _return = aggregator_future.get();
      }
    }

    // the step above created the target table on all nodes
    // now the table needs data population
    if (pw.is_ctas || pw.is_itas) {
      // tas used by both ctas and itas
      std::unique_ptr<Parser::InsertIntoTableAsSelectStmt> tas = NULL;

      if (pw.is_itas) {
        const auto query_ra =
            mapd_handler_
                ->parse_to_ra(query_state_proxy, query_str, {}, false, system_parameters)
                .first.plan_result;

        rapidjson::Document ddl_query;
        ddl_query.Parse(query_ra);
        CHECK(ddl_query.HasMember("payload"));
        CHECK(ddl_query["payload"].IsObject());
        rapidjson::Value payload = ddl_query["payload"].GetObject();
        tas = std::make_unique<Parser::InsertIntoTableAsSelectStmt>(
            Parser::InsertIntoTableAsSelectStmt(payload));

      } else if (pw.is_ctas) {
        const auto query_ra =
            mapd_handler_
                ->parse_to_ra(query_state_proxy, query_str, {}, false, system_parameters)
                .first.plan_result;

        rapidjson::Document ddl_query;
        ddl_query.Parse(query_ra);
        CHECK(ddl_query.HasMember("payload"));
        CHECK(ddl_query["payload"].IsObject());
        rapidjson::Value payload = ddl_query["payload"].GetObject();
        tas = std::make_unique<Parser::CreateTableAsSelectStmt>(
            Parser::CreateTableAsSelectStmt(payload));
      }
      CHECK(tas);

      try {
        // Previously we lock the leaf_flow at the outside of this try-catch clause
        // but we need to grab the lock in here to avoid deadlock when
        // the exception is thrown during ITAS/CTAS, i.e., interruption
        mapd_unique_lock<mapd_shared_mutex> leaf_flow_lock(leafFlowMutex_);
        // using thrift distributed leafs connector
        ThriftDistributedItasLeafConnector connector(mapd_handler_,
                                                     execute_calcite_permissable_query);
        tas->set_leaf_aggregator(&leaf_aggregator);
        tas->leafs_connector_ = &connector;
        const auto clock_begin = timer_start();
        tas->execute(*session_ptr);
        _return.total_time_ms += timer_stop(clock_begin);
        _return.execution_time_ms = _return.total_time_ms;
      } catch (...) {
        try {
          // drop the created table in case of an error...
          if (pw.is_ctas) {
            VLOG(1) << "CTAS Failed, drop the table (" << tas->get_table() << ")";
            std::string drop_stmt = "DROP TABLE " + tas->get_table() + ";";
            TQueryResult drop_result;
            cluster_execute(drop_result,
                            query_state_proxy,
                            drop_stmt,
                            false,
                            "",
                            -1,
                            -1,
                            system_parameters);
          }
        } catch (...) {
          // eat it
        }

        throw;
      }
    }
  }
#else
  throw_distributed_disabled();
#endif  // MAPD_EDITION_EE
}

int64_t MapDLeafHandler::query_get_outer_fragment_count(const TSessionId& session,
                                                        const std::string& select_query) {
#ifdef MAPD_EDITION_EE
  const auto session_info = mapd_handler_->get_session_copy(session);
  const auto& catalog = session_info.getCatalog();

  auto session_copy = session_info;
  auto session_ptr = std::shared_ptr<Catalog_Namespace::SessionInfo>(
      &session_copy, boost::null_deleter());
  auto query_state = query_state::QueryState::create(session_ptr, select_query);

  auto executor = Executor::getExecutor(Executor::UNITARY_EXECUTOR_ID);
  const auto device_type = ExecutorDeviceType::CPU;
  auto calcite_mgr = catalog.getCalciteMgr();

  // TODO MAT this should actually get the global or the session parameter for
  // view optimization
  const auto calciteQueryParsingOption =
      calcite_mgr->getCalciteQueryParsingOption(true, false, true);
  const auto calciteOptimizationOption =
      calcite_mgr->getCalciteOptimizationOption(false, g_enable_watchdog, {});
  const auto query_ra = calcite_mgr
                            ->process(query_state->createQueryStateProxy(),
                                      pg_shim(select_query),
                                      calciteQueryParsingOption,
                                      calciteOptimizationOption)
                            .plan_result;
  RelAlgExecutor ra_executor(executor.get(), catalog, query_ra);
  CompilationOptions co = {device_type, true, ExecutorOptLevel::Default, false};
  ExecutionOptions eo = {false,
                         false,
                         true,
                         false,
                         true,
                         false,
                         false,
                         false,
                         false,
                         10000,
                         false,
                         false,
                         0.9,
                         false};
  auto frag_count = ra_executor.getOuterFragmentCount(co, eo);

  return static_cast<int64_t>(frag_count);
#else
  throw_distributed_disabled();
#endif  // MAPD_EDITION_EE
};

void MapDLeafHandler::check_table_consistency(TTableMeta& _return,
                                              const TSessionId& session,
                                              const int32_t table_id) {
#ifdef MAPD_EDITION_EE
  const auto session_info = mapd_handler_->get_session_copy(session);
  const auto& cat = session_info.getCatalog();

  const auto td = cat.getMetadataForTable(table_id);
  if (!td) {
    throw std::runtime_error("Failed to find table with id " + std::to_string(table_id) +
                             " on leaf");
  }

  // check value of last table id in repo
  auto td_list = cat.getAllTableMetadata();
  if (td_list.empty()) {
    return;
  }
  td_list.sort(compare_td_id);

  _return.table_name = td->tableName;
  _return.num_cols = td->nColumns;
  _return.is_view = td->isView;
  _return.is_replicated = table_is_replicated(td);
  _return.shard_count = td->nShards;
  _return.max_rows = td->maxRows;
  _return.max_table_id = td_list.back()->tableId;
#else
  throw_distributed_disabled();
#endif  // MAPD_EDITION_EE
}

void MapDLeafHandler::start_query(TPendingQuery& _return,
                                  const TSessionId& leaf_session,
                                  const TSessionId& parent_session,
                                  const std::string& query_ra,
                                  const std::string& start_time_str,
                                  const bool just_explain,
                                  const std::vector<int64_t>& outer_fragment_indices) {
#ifdef MAPD_EDITION_EE
  const auto session_info = mapd_handler_->get_session_copy(leaf_session);
  const auto& cat = session_info.getCatalog();
  std::vector<size_t> outer_frags;
  for (auto idx : outer_fragment_indices) {
    outer_frags.push_back(static_cast<size_t>(idx));
  }
  auto executor = Executor::getExecutor(Executor::UNITARY_EXECUTOR_ID,
                                        mapd_handler_->jit_debug_ ? "/tmp" : "",
                                        mapd_handler_->jit_debug_ ? "mapdquery" : "",
                                        mapd_handler_->system_parameters_);
  executor->setCatalog(&cat);

  auto ra_executor = std::make_unique<RelAlgExecutor>(executor.get(), cat, query_ra);
  bool is_system_table_query{false};
  for (auto table_id : ra_executor->getPhysicalTableIds()) {
    // TODO: Logic is similar to that in DBHandler. Move to shared function.
    auto td = cat.getMetadataForTable(table_id, false);
    CHECK(td);
    if (td->is_system_table) {
      if (g_enable_system_tables) {
        // Reset system table fragmenter in order to force chunk metadata refetch.
        auto table_schema_lock =
            lockmgr::TableSchemaLockMgr::getWriteLockForTable(cat, td->tableName);
        auto table_data_lock =
            lockmgr::TableDataLockMgr::getWriteLockForTable(cat, td->tableName);
        cat.removeFragmenterForTable(td->tableId);
        cat.getMetadataForTable(td->tableId, true);
        is_system_table_query = true;
      } else {
        throw std::runtime_error(
            "Query cannot be executed because use of system tables is currently "
            "disabled.");
      }
    }
  }

  ra_executor->prepareForeignTables();

  bool force_cpu_execution = (mapd_handler_->cpu_mode_only_ || is_system_table_query);

  CompilationOptions co = CompilationOptions::defaults(
      force_cpu_execution ? ExecutorDeviceType::CPU
                          : session_info.get_executor_device_type());
  co.with_dynamic_watchdog = g_enable_dynamic_watchdog;
  ExecutionOptions eo = {false,
                         false,
                         mapd_handler_->allow_multifrag_,
                         just_explain,
                         mapd_handler_->allow_loop_joins_,
                         g_enable_watchdog,
                         mapd_handler_->jit_debug_,
                         false,
                         g_enable_dynamic_watchdog,
                         g_dynamic_watchdog_time_limit,
                         false,
                         false,
                         mapd_handler_->system_parameters_.gpu_input_mem_limit,
                         g_enable_runtime_query_interrupt,
                         g_running_query_interrupt_freq,
                         g_pending_query_interrupt_freq,
                         ExecutorType::Native,
                         outer_frags};
  RelAlgExecutionOptions ra_eo{co, eo, nullptr, 0};
  ra_executor->prepareForSystemTableExecution(co);
  auto closure = PendingExecutionClosure::create(std::move(ra_executor), cat, ra_eo);
  _return.id = closure->getId();
  _return.column_ranges = column_ranges_to_thrift(closure->getColRangeCache());
  _return.dictionary_generations =
      string_dictionary_generations_to_thrift(closure->getStringDictionaryGenerations());
  _return.table_generations = table_generations_to_thrift(closure->getTableGenerations());
  _return.parent_session_id = parent_session;
#else
  throw_distributed_disabled();
#endif  // MAPD_EDITION_EE
}

#ifdef MAPD_EDITION_EE
TableGenerations table_generations_from_thrift(
    const std::vector<TTableGeneration>& thrift_table_generations) {
  TableGenerations table_generations;
  for (const auto& thrift_table_generation : thrift_table_generations) {
    table_generations.setGeneration(thrift_table_generation.table_id,
                                    TableGeneration{thrift_table_generation.tuple_count,
                                                    thrift_table_generation.start_rowid});
  }
  return table_generations;
}
#endif  // MAPD_EDITION_EE

void MapDLeafHandler::execute_query_step(TStepResult& _return,
                                         const TPendingQuery& pending_query,
                                         const TSubqueryId subquery_id,
                                         const std::string& start_time_str) {
#ifdef MAPD_EDITION_EE
  auto executor = Executor::getExecutor(Executor::UNITARY_EXECUTOR_ID).get();
  if (g_enable_runtime_query_interrupt) {
    // currently this code path is used for SELECT query
    // and for importer task we use `set_cur_session` method
    // to register the session info (see DBHandler.cpp::2916)
    auto query_str = "STEP-" + std::to_string(pending_query.id);
    executor->enrollQuerySession(pending_query.parent_session_id,
                                 query_str,
                                 start_time_str,
                                 Executor::UNITARY_EXECUTOR_ID,
                                 QuerySessionStatus::QueryStatus::RUNNING_QUERY_KERNEL);
  }

  ScopeGuard clearRuntimeInterruptStatus = [&executor, &pending_query, &start_time_str] {
    // reset the runtime query interrupt status
    if (g_enable_runtime_query_interrupt) {
      // in dist mode, agg node controls queued query request so each leaf does not need
      // to consider spin_lock (in other words, the agg node manages the spin lock)
      executor->clearQuerySessionStatus(pending_query.parent_session_id, start_time_str);
      // reset the interrupt status here since only agg_node uses spin_lock so each leaf
      // node has no chance to reset the interrupt status
      executor->resetInterrupt();
    }
  };

  const auto first_step_result = PendingExecutionClosure::executeQueryStep(
      pending_query.id,
      subquery_id,
      ThriftSerializers::column_ranges_from_thrift(pending_query.column_ranges),
      ThriftSerializers::string_dictionary_generations_from_thrift(
          pending_query.dictionary_generations),
      table_generations_from_thrift(pending_query.table_generations));
  const auto& result_set = first_step_result.result.getRows();
  const auto time_to_serialize =
      measure<>::execution([&]() { result_set->serialize(_return.serialized_rows); });

  LOG(INFO) << _return.serialized_rows.descriptor.entry_count
            << " rows being returned, total time to serialize was " << time_to_serialize
            << "ms, Time to compress was "
            << _return.serialized_rows.total_compression_time_ms << "ms."
            << " Uncompressed size was " << _return.serialized_rows.buffers_total_size
            << " bytes.";

  _return.execution_finished = first_step_result.is_outermost_query;
  _return.merge_type = first_step_result.merge_type == MergeType::Reduce
                           ? TMergeType::REDUCE
                           : TMergeType::UNION;
  _return.sharded = true;  // TODO(alex)
  _return.row_desc = ThriftSerializers::target_meta_infos_to_thrift(
      first_step_result.result.getTargetsMeta());
  _return.node_id = first_step_result.node_id;
#else
  throw_distributed_disabled();
#endif  // MAPD_EDITION_EE
}

struct DistributedInsertConnector
    : public Fragmenter_Namespace::InsertDataLoader::DistributedConnector {
  ~DistributedInsertConnector() override {}
  DistributedInsertConnector(LeafAggregator* leaf_aggregator);
  size_t leafCount() override;
  void insertDataToLeaf(const Catalog_Namespace::SessionInfo& parent_session_info,
                        const size_t leaf_idx,
                        Fragmenter_Namespace::InsertData& insert_data) override;
  void insertChunksToLeaf(
      const Catalog_Namespace::SessionInfo& parent_session_info,
      const size_t leaf_idx,
      const Fragmenter_Namespace::InsertChunks& insert_chunks) override;
  LeafAggregator* leaf_aggregator_;
  void checkpoint(const Catalog_Namespace::SessionInfo& session, int tableId) override;
  void rollback(const Catalog_Namespace::SessionInfo& session, int tableId) override;
};

std::unique_ptr<Fragmenter_Namespace::InsertDataLoader::DistributedConnector>
create_distributed_insert_connector(LeafAggregator* leaf_aggregator) {
  return std::make_unique<DistributedInsertConnector>(leaf_aggregator);
}

DistributedInsertConnector::DistributedInsertConnector(LeafAggregator* leaf_aggregator)
    : leaf_aggregator_(leaf_aggregator) {
  CHECK(leaf_aggregator_);
}

size_t DistributedInsertConnector::leafCount() {
  CHECK(leaf_aggregator_);
  return leaf_aggregator_->leafCount();
}

void DistributedInsertConnector::insertChunksToLeaf(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const size_t leaf_idx,
    const Fragmenter_Namespace::InsertChunks& insert_chunks) {
  insert_chunks_to_leaf(parent_session_info, leaf_idx, insert_chunks, leaf_aggregator_);
}

void DistributedInsertConnector::insertDataToLeaf(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const size_t leaf_idx,
    Fragmenter_Namespace::InsertData& insert_data) {
  insert_data_to_leaf(parent_session_info, leaf_idx, insert_data, leaf_aggregator_);
}

void DistributedInsertConnector::checkpoint(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    int table_id) {
  leaf_aggregator_->checkpointLeaves(parent_session_info, table_id);
}

void DistributedInsertConnector::rollback(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    int table_id) {
  rollback_leaves(parent_session_info, table_id, leaf_aggregator_);
}

void MapDLeafHandler::broadcast_serialized_rows(const TSerializedRows& serialized_rows,
                                                const TRowDescriptor& row_desc,
                                                const TQueryId query_id,
                                                const TSubqueryId subquery_id,
                                                const bool is_final_subquery_result) {
#ifdef MAPD_EDITION_EE

  std::unique_ptr<ResultSet> unserialized_result_set;

  unserialized_result_set = ResultSet::unserialize(
      serialized_rows, PendingExecutionClosure::getExecutor(query_id));

  std::shared_ptr<ResultSet> result_set(unserialized_result_set.release());

  const auto target_meta = ThriftSerializers::target_meta_infos_from_thrift(row_desc);
  const auto step_result =
      std::make_shared<const ExecutionResult>(result_set, target_meta);
  PendingExecutionClosure::setStepResultForQuery(
      query_id, subquery_id, is_final_subquery_result, step_result);
#else
  throw_distributed_disabled();
#endif  // MAPD_EDITION_EE
}

void MapDLeafHandler::flush_queue() {
#ifdef MAPD_EDITION_EE
  if (g_cluster && !mapd_handler_->leaf_aggregator_.leafCount()) {
    // check if there is a distributed query running already
    // this will remove it if it is once lock is available
    PendingExecutionClosure::flush();
  }
#else
  throw_distributed_disabled();
#endif  // MAPD_EDITION_EE
}
