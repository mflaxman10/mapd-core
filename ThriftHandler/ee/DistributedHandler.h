/*
 * Copyright 2022 HEAVY.AI, Inc.
 */

#pragma once

#include "ThriftHandler/DBHandler.h"

class HeavyDBAggHandler {
 public:
  ~HeavyDBAggHandler() {}

 private:
  HeavyDBAggHandler(DBHandler* db_handler) : db_handler_(db_handler) {
    CHECK(db_handler_ && db_handler_->leaf_aggregator_.leafCount() > 0);
  }

  void cluster_execute(TQueryResult& _return,
                       QueryStateProxy,
                       const std::string& query_str,
                       const bool column_format,
                       const std::string& nonce,
                       const int32_t first_n,
                       const int32_t at_most_n,
                       const SystemParameters& system_parameters);

  DBHandler* db_handler_;
  friend class DBHandler;
  heavyai::shared_mutex leafFlowMutex_;
};

std::unique_ptr<Fragmenter_Namespace::InsertDataLoader::InsertConnector>
create_distributed_insert_connector(LeafAggregator* leaf_aggregator);

class HeavyDBLeafHandler {
 public:
  ~HeavyDBLeafHandler() {}

 private:
  HeavyDBLeafHandler(DBHandler* db_handler) : db_handler_(db_handler) {
    CHECK(g_cluster && db_handler_ && db_handler_->leaf_aggregator_.leafCount() == 0);
  }

  int64_t query_get_outer_fragment_count(const TSessionId& session,
                                         const std::string& select_query);

  void check_table_consistency(TTableMeta& _return,
                               const TSessionId& session,
                               const int32_t table_id);

  void start_query(TPendingQuery& _return,
                   const TSessionId& leaf_session,
                   const TSessionId& parent_session,
                   const std::string& serialized_rel_alg_dag,
                   const std::string& start_time_str,
                   const bool just_explain,
                   const std::vector<int64_t>& outer_fragment_indices);

  void execute_query_step(TStepResult& _return,
                          const TPendingQuery& pending_query,
                          const TSubqueryId subquery_id,
                          const std::string& start_time_str);

  void broadcast_serialized_rows(const TSerializedRows& serialized_rows,
                                 const TRowDescriptor& row_desc,
                                 const TQueryId query_id,
                                 const TSubqueryId subquery_id,
                                 const bool is_final_subquery_result);

  void flush_queue();

  DBHandler* db_handler_;
  friend class DBHandler;
};
