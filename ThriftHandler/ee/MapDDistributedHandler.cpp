#include "MapDDistributedHandler.h"
#include <blosc.h>
#include "MapDServer.h"
#include "QueryEngine/PendingExecutionClosure.h"
#include "Shared/Compressor.h"
#include "gen-cpp/CalciteServer.h"

extern int64_t g_compression_limit_bytes;

namespace {

#ifdef MAPD_EDITION_EE
TQueryResult aggregate_execution_times(const std::vector<TQueryResult>& all_results) {
  for (const auto& result : all_results) {
    CHECK(result.row_set.rows.empty() && result.row_set.columns.empty());
  }
  const auto max_execution_time_it =
      std::max_element(all_results.begin(),
                       all_results.end(),
                       [](const TQueryResult& lhs, const TQueryResult& rhs) {
                         return lhs.execution_time_ms < rhs.execution_time_ms;
                       });
  const auto max_total_time_it =
      std::max_element(all_results.begin(),
                       all_results.end(),
                       [](const TQueryResult& lhs, const TQueryResult& rhs) {
                         return lhs.total_time_ms < rhs.total_time_ms;
                       });
  TQueryResult agggregated_result;
  agggregated_result.execution_time_ms = max_execution_time_it->execution_time_ms;
  agggregated_result.total_time_ms = max_total_time_it->total_time_ms;
  return agggregated_result;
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

      dst_block.__set_fixed_len_data(std::string(
          reinterpret_cast<const char*>(src_block.numbersPtr), dst_data.num_rows * size));
    }
  }
}

void MapDAggHandler::cluster_execute(TQueryResult& _return,
                                     const Catalog_Namespace::SessionInfo& session_info,
                                     const std::string& query_str,
                                     const bool column_format,
                                     const std::string& nonce,
                                     const int32_t first_n,
                                     const int32_t at_most_n,
                                     const MapDParameters& mapd_parameters) {
#ifdef MAPD_EDITION_EE

  auto execute_calcite_permissable_query =
      [this, mapd_parameters](TQueryResult& _return,
                              const Catalog_Namespace::SessionInfo& session_info,
                              const std::string& query_str,
                              const ParserWrapper& pw) {
        OptionalTableMap tableNames = TableMap{};
        auto& leaf_aggregator = mapd_handler_->leaf_aggregator_;
        const auto query_ra = mapd_handler_->parse_to_ra(
            query_str, {}, session_info, tableNames, mapd_parameters);

        // UPDATE/DELETE needs to get a checkpoint lock as the first lock
        mapd_unique_lock<mapd_shared_mutex> chkptlLock;
        for (const auto& table : tableNames.value()) {
          if (table.second) {
            chkptlLock = getTableLock<mapd_shared_mutex, mapd_unique_lock>(
                session_info.getCatalog(), table.first, LockType::CheckpointLock);
          }
        }
        // COPY_TO/SELECT: get read ExecutorOuterLock >> read UpdateDeleteLock locks
        mapd_shared_lock<mapd_shared_mutex> executeReadLock(
            *LockMgr<mapd_shared_mutex, bool>::getMutex(ExecutorOuterLock, true));
        std::vector<std::shared_ptr<VLock>> readUpdateDeleteLocks;
        getTableLocks<mapd_shared_mutex>(session_info.getCatalog(),
                                         tableNames.value(),
                                         readUpdateDeleteLocks,
                                         LockType::UpdateDeleteLock);

        ExecutionOptions eo = {false,
                               mapd_handler_->allow_multifrag_,
                               pw.is_select_explain,
                               mapd_handler_->allow_loop_joins_,
                               g_enable_watchdog,
                               mapd_handler_->jit_debug_,
                               false,
                               g_enable_dynamic_watchdog,
                               g_dynamic_watchdog_time_limit,
                               false,
                               false,
                               mapd_handler_->mapd_parameters_.gpu_input_mem_limit};
        auto executor =
            Executor::getExecutor(session_info.getCatalog().getCurrentDB().dbId);
        const auto clock_begin = timer_start();
        const auto result =
            leaf_aggregator.execute(executor.get(), session_info, query_ra, eo);
        _return.total_time_ms = timer_stop(clock_begin);
        _return.execution_time_ms = _return.total_time_ms - result.rs->getQueueTime();
        return result;
      };

  ParserWrapper pw{query_str};
  OptionalTableMap tableNames = TableMap{};
  auto& leaf_aggregator = mapd_handler_->leaf_aggregator_;
  if (is_calcite_path_permissable(pw)) {
    if (pw.is_select_calcite_explain) {
      OptionalTableMap tableNames;
      const auto query_ra = mapd_handler_->parse_to_ra(
          query_str, {}, session_info, tableNames, mapd_parameters);
      // return the ra as the result
      mapd_handler_->convert_explain(_return, ResultSet(query_ra), true);
      return;
    }

    const auto result =
        execute_calcite_permissable_query(_return, session_info, query_str, pw);
    mapd_handler_->convert_rows(
        _return, result.targets_meta, *(result.rs), column_format, first_n, at_most_n);
  } else if (pw.is_update_dml) {
    leaf_aggregator.leafCatalogConsistencyCheck(session_info);

    std::unique_ptr<Planner::RootPlan> plan_ptr(mapd_handler_->parse_to_plan_legacy(
        MapDHandler::apply_copy_to_shim(query_str), session_info, "validate"));
    const auto stmt_type = plan_ptr->get_stmt_type();
    CHECK_EQ(kINSERT, stmt_type);
    const auto td =
        session_info.getCatalog().getMetadataForTable(plan_ptr->get_result_table_id());
    CHECK(td);
    if (td && td->nShards) {
      throw std::runtime_error("Cannot execute a cluster insert into a sharded table");
    }
    if (td->partitions == "REPLICATED") {
      // This is just a placeholder, we need real replication.
      auto all_results = leaf_aggregator.forwardQueryToLeaves(session_info, query_str);
      _return = aggregate_execution_times(all_results);
    } else {
      std::random_device rd;
      std::mt19937_64 gen(rd());
      std::uniform_int_distribution<size_t> dis;
      const auto leaf_idx = dis(gen) % leaf_aggregator.leafCount();
      _return = leaf_aggregator.forwardQueryToLeaf(session_info, query_str, leaf_idx);
    }
  } else {
    if (pw.is_copy || pw.is_validate) {
      // dont stop on validate or else we will not see the issues
      if (pw.is_copy) {
        leaf_aggregator.leafCatalogConsistencyCheck(session_info);
      }
      mapd_handler_->sql_execute_impl(_return,
                                      session_info,
                                      query_str,
                                      column_format,
                                      nonce,
                                      session_info.get_executor_device_type(),
                                      first_n,
                                      at_most_n);
      return;
    }

    {
      // lock is required to confirm the leaf and aggr executions all happen in same order
      mapd_unique_lock<mapd_shared_mutex> leafFlowLock(leafFlowMutex_);
      std::future<TQueryResult> aggregator_future{std::async(
          std::launch::async,
          [column_format, first_n, at_most_n, &nonce, &query_str, &session_info, this] {
            TQueryResult result;
            mapd_handler_->sql_execute_impl(result,
                                            session_info,
                                            query_str,
                                            column_format,
                                            nonce,
                                            session_info.get_executor_device_type(),
                                            first_n,
                                            at_most_n);
            return result;
          })};
      auto all_results = leaf_aggregator.forwardQueryToLeaves(session_info, query_str);
      all_results.push_back(aggregator_future.get());
      _return = aggregate_execution_times(all_results);
    }

    if (pw.is_ctas) {
      // the step above created the target table on all nodes
      // now the table needs data population
      SQLParser parser;
      std::list<std::unique_ptr<Parser::Stmt>> parse_trees;
      std::string last_parsed;
      CHECK_EQ(parser.parse(query_str, parse_trees, last_parsed), 0);
      CHECK_EQ(parse_trees.size(), size_t(1));
      auto stmt = parse_trees.front().get();
      Parser::CreateTableAsSelectStmt* ctas =
          dynamic_cast<Parser::CreateTableAsSelectStmt*>(stmt);
      CHECK(ctas);

      struct ThriftDistributedCtasLeafConnector
          : public CreateTableAsSelectStmt::DistributedConnector {
       public:
        ThriftDistributedCtasLeafConnector(
            MapDHandler* handler,
            decltype(execute_calcite_permissable_query) execute_query)
            : mapd_handler_(handler), execute_calcite_permissable_query_(execute_query){};
        virtual ~ThriftDistributedCtasLeafConnector(){};

        AggregatedResult query(const Catalog_Namespace::SessionInfo& parent_session_info,
                               std::string& sql_query_string) override {
          TQueryResult result;
          ParserWrapper pw{sql_query_string};
          return execute_calcite_permissable_query_(
              result, parent_session_info, sql_query_string, pw);
        }
        size_t leafCount() override {
          return mapd_handler_->leaf_aggregator_.leafCount();
        }
        void insertDataToLeaf(const Catalog_Namespace::SessionInfo& parent_session_info,
                              const size_t leaf_idx,
                              Fragmenter_Namespace::InsertData& insert_data) override {
          TInsertData dst_data;
          convert_to_distributed_insert_data(parent_session_info, insert_data, dst_data);

          const TableDescriptor* td =
              parent_session_info.getCatalog().getMetadataForTable(insert_data.tableId);
          mapd_unique_lock<mapd_shared_mutex> table_lock =
              getTableLock<mapd_shared_mutex, mapd_unique_lock>(
                  parent_session_info.getCatalog(),
                  td->tableName,
                  LockType::UpdateDeleteLock);
          if (table_is_replicated(td)) {
            int leaf_count = mapd_handler_->leaf_aggregator_.leafCount();
            for (int leaf = 0; leaf < leaf_count; leaf++) {
              mapd_handler_->leaf_aggregator_.insertDataToLeaf(
                  parent_session_info, leaf, dst_data);
            }
          } else {
            mapd_handler_->leaf_aggregator_.insertDataToLeaf(
                parent_session_info, leaf_idx, dst_data);
          }
        }

        void checkpoint(const Catalog_Namespace::SessionInfo& parent_session_info,
                        int tableId) override {
          auto& catalog = parent_session_info.getCatalog();
          auto dbId = catalog.getCurrentDB().dbId;
          mapd_handler_->leaf_aggregator_.checkpointLeaf(
              parent_session_info, dbId, tableId);
        }

        const LeafHostInfo* get_sds_host_info() override {
          CHECK(mapd_handler_->string_leaves_.size() == 1);
          return &mapd_handler_->string_leaves_[0];
        }

       private:
        MapDHandler* mapd_handler_;
        decltype(execute_calcite_permissable_query) execute_calcite_permissable_query_;
      };

      try {
        // using thrift distributed leafs connector
        ThriftDistributedCtasLeafConnector connector(mapd_handler_,
                                                     execute_calcite_permissable_query);
        ctas->leafs_connector_ = &connector;
        const auto clock_begin = timer_start();
        ctas->execute(session_info);
        _return.total_time_ms += timer_stop(clock_begin);
        _return.execution_time_ms = _return.total_time_ms;
      } catch (...) {
        try {
          // drop the created table in case of an error...
          std::string drop_stmt = "DROP TABLE " + ctas->get_table() + ";";
          TQueryResult drop_result;
          cluster_execute(
              drop_result, session_info, drop_stmt, false, "", -1, -1, mapd_parameters);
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
                                  const TSessionId& session,
                                  const std::string& query_ra,
                                  const bool just_explain) {
#ifdef MAPD_EDITION_EE
  const auto session_info = mapd_handler_->get_session_copy(session);
  const auto& cat = session_info.getCatalog();

  // UPDATE/DELETE needs to get a checkpoint lock as the first lock
  std::map<std::string, bool> tableNames;
  getTableNames(tableNames, query_ra);
  for (const auto& table : tableNames) {
    if (table.second) {
      chkptlLock.reset(new mapd_unique_lock<mapd_shared_mutex>(
          *LockMgr<mapd_shared_mutex, ChunkKey>::getMutex(LockType::CheckpointLock,
                                                          ChunkKey())));
      *chkptlLock = getTableLock<mapd_shared_mutex, mapd_unique_lock>(
          session_info.getCatalog(), table.first, LockType::CheckpointLock);
    }
  }
  // COPY_TO/SELECT: get read ExecutorOuterLock >> read UpdateDeleteLock locks
  //! these locks are semi-persistent! A query thru this path seems in 2+ phases using
  // multiple Thrift requests between aggregator and leaf, so we need these locks
  // span over multi phases till query result is released in execute_first_step!
  executeReadLock.reset(new mapd_shared_lock<mapd_shared_mutex>(
      *LockMgr<mapd_shared_mutex, bool>::getMutex(ExecutorOuterLock, true)));
  readUpdateDeleteLocks.reset(new std::vector<std::shared_ptr<VLock>>);
  getTableLocks<mapd_shared_mutex>(session_info.getCatalog(),
                                   tableNames,
                                   *readUpdateDeleteLocks,
                                   LockType::UpdateDeleteLock);

  CompilationOptions co = {session_info.get_executor_device_type(),
                           true,
                           ExecutorOptLevel::Default,
                           g_enable_dynamic_watchdog};
  ExecutionOptions eo = {false,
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
                         mapd_handler_->mapd_parameters_.gpu_input_mem_limit};
  RelAlgExecutionOptions ra_eo{co, eo, nullptr, 0};
  auto executor = Executor::getExecutor(cat.getCurrentDB().dbId,
                                        mapd_handler_->jit_debug_ ? "/tmp" : "",
                                        mapd_handler_->jit_debug_ ? "mapdquery" : "",
                                        mapd_handler_->mapd_parameters_,
                                        nullptr);
  auto ra_executor = boost::make_unique<RelAlgExecutor>(executor.get(), cat);
  const auto ra = deserialize_ra_dag(query_ra, cat, ra_executor.get());
  auto closure = PendingExecutionClosure::create(ra, std::move(ra_executor), cat, ra_eo);
  _return.id = closure->getId();
  _return.column_ranges = column_ranges_to_thrift(closure->getColRangeCache());
  _return.dictionary_generations =
      string_dictionary_generations_to_thrift(closure->getStringDictionaryGenerations());
  _return.table_generations = table_generations_to_thrift(closure->getTableGenerations());
#else
  throw_distributed_disabled();
#endif  // MAPD_EDITION_EE
}

void MapDLeafHandler::execute_first_step(TStepResult& _return,
                                         const TPendingQuery& pending_query) {
#ifdef MAPD_EDITION_EE
  // move the semi-persistent locks to make them become auto scoped so that
  // they will be released but won't be until first_step_result is destructed.
  auto chkptlLock2 = std::move(chkptlLock);
  auto executeReadLock2 = std::move(executeReadLock);
  auto readUpdateDeleteLocks2 = std::move(readUpdateDeleteLocks);

  const auto first_step_result = PendingExecutionClosure::executeNextStep(
      pending_query.id,
      column_ranges_from_thrift(pending_query.column_ranges),
      string_dictionary_generations_from_thrift(pending_query.dictionary_generations),
      table_generations_from_thrift(pending_query.table_generations));
  const auto& result_set = first_step_result.result.getRows();
  std::unique_ptr<std::string> serialized_result_set;

  const auto time_to_serialize = measure<>::execution([&]() {
    serialized_result_set = std::make_unique<std::string>(result_set->serialize());
    _return.uncompressed_size = serialized_result_set->size();
  });
  const auto time_to_compress = measure<>::execution([&]() {
    // zip data here
    auto compressor = BloscCompressor::getCompressor();
    _return.serialized_rows = compressor->compress(*(serialized_result_set.get()));
  });
  LOG(INFO) << result_set->rowCount(0) << " rows being returned, time to serialize was "
            << time_to_serialize << "ms, serialized to " << serialized_result_set->size()
            << " bytes. "
            << "Size of uncompressed resultset to broadcast "
            << _return.uncompressed_size;
  if (serialized_result_set->size() != _return.serialized_rows.size()) {
    // only log compression info if we managed to compress
    LOG(INFO) << "Size of compressed resultset to broadcast "
              << _return.serialized_rows.size() << " time to compress "
              << time_to_compress;
  }

  if (_return.serialized_rows.size() > MapDHandler::max_bytes_for_thrift()) {
    throw std::runtime_error("Serialized rows too big: " +
                             std::to_string(_return.serialized_rows.size()) + " bytes");
  }
  _return.execution_finished = first_step_result.is_outermost_query;
  _return.merge_type = first_step_result.merge_type == MergeType::Reduce
                           ? TMergeType::REDUCE
                           : TMergeType::UNION;
  _return.sharded = true;  // TODO(alex)
  _return.row_desc =
      mapd_handler_->convert_target_metainfo(first_step_result.result.getTargetsMeta());
  _return.node_id = first_step_result.node_id;
#else
  throw_distributed_disabled();
#endif  // MAPD_EDITION_EE
}

void MapDLeafHandler::broadcast_serialized_rows(const std::string& serialized_rows,
                                                const TRowDescriptor& row_desc,
                                                const int64_t uncompressed_size,
                                                const TQueryId query_id) {
#ifdef MAPD_EDITION_EE

  std::unique_ptr<ResultSet> unserialized_result_set;
  auto compressor = BloscCompressor::getCompressor();
  // unzip data here
  unserialized_result_set =
      ResultSet::unserialize(compressor->decompress(serialized_rows, uncompressed_size),
                             PendingExecutionClosure::getExecutor(query_id));

  std::shared_ptr<ResultSet> result_set(unserialized_result_set.release());
  const auto target_meta = target_meta_infos_from_thrift(row_desc);
  const auto subquery_result =
      std::make_shared<const ExecutionResult>(result_set, target_meta);
  PendingExecutionClosure::setCurrentSubqueryResult(query_id, subquery_result);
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
