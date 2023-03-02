/*
 * Copyright 2022 HEAVY.AI, Inc.
 */

#pragma once

#include "LeafHostInfo.h"
#include "PersistentLeafClient.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

#include "Catalog/Catalog.h"
#include "DataMgr/MemoryLevel.h"
#include "Distributed/AggregatedResult.h"
#include "QueryEngine/TargetMetaInfo.h"
#include "Shared/heavyai_shared_mutex.h"

#ifdef HAVE_RENDERING
#include "QueryRenderer/Interface/RenderQueryRunnerInterface.h"
#include "QueryRenderer/Interface/RenderRequestInfo.h"
#include "QueryRenderer/Interface/RenderSessionKey.h"
#endif

class HeavyClient;
class ResultSet;
class Executor;
class RenderInfo;
class ParserWrapper;
class RelAlgDag;

namespace QueryRenderer {
class QueryRenderManager;
class RenderSession;
}  // namespace QueryRenderer

struct ExecutionOptions;

using LeafSessionMap = std::map<TSessionId, std::vector<TSessionId>>;

class LeafAggregator {
 public:
  LeafAggregator(const std::vector<LeafHostInfo>& leaves);

  AggregatedResult execute(Executor* executor,
                           const Catalog_Namespace::SessionInfo& parent_session_info,
                           const std::string& query_ra,
                           const std::string& query_str,
                           const std::string& query_start_time_str,
                           const ExecutionOptions& eo,
                           const bool is_update_delete,
                           RenderInfo* render_info = nullptr,
                           std::vector<std::vector<size_t>> outer_fragment_indices = {});

  static bool queryShouldRunOnLeaves(const ParserWrapper& pw,
                                     const std::string& query_str,
                                     const Catalog_Namespace::SessionInfo& session_info);

#ifdef HAVE_RENDERING
  QueryRenderer::RenderRequestInfo render(
      const std::string& nonce,
      QueryRenderer::QueryRenderManager* render_manager,
      const QueryRenderer::RenderSession& render_session,
      QueryRenderer::RenderQueryRunnerUqPtr render_query_runner);

  TPixelTableRowResult getResultRowForPixelOnLeaf(
      const ::QueryRenderer::RenderSessionKey& render_session_key,
      const TPixel& pixel,
      const std::map<std::string, std::vector<std::string>>& table_col_names,
      const bool column_format,
      const int32_t pixelRadius,
      const std::string& nonce,
      const size_t leaf_idx);
#endif  // HAVE_RENDERING

  // Run before any commands that modify catalog or data on disk
  void leafCatalogConsistencyCheck(
      const Catalog_Namespace::SessionInfo& parent_session_info);

  // Used for DDL statements
  std::map<size_t, TQueryResult> forwardQueryToLeaves(
      const Catalog_Namespace::SessionInfo& parent_session_info,
      const std::string& query_str);

  std::map<size_t, TQueryResult> forwardQueryToLeavesUnlocked(
      const Catalog_Namespace::SessionInfo& parent_session_info,
      const std::string& query_str);

  TQueryResult forwardQueryToLeaf(
      const Catalog_Namespace::SessionInfo& parent_session_info,
      const std::string& query_str,
      const size_t leaf_idx);

  void insertChunksToLeaf(const Catalog_Namespace::SessionInfo& parent_session_info,
                          const size_t leaf_idx,
                          const TInsertChunks& thrift_insert_chunks);

  void insertDataToLeaf(const Catalog_Namespace::SessionInfo& parent_session_info,
                        const size_t leaf_idx,
                        const TInsertData& thrift_insert_data);

  void checkpointLeaves(const Catalog_Namespace::SessionInfo& parent_session_info,
                        const int32_t logical_table_id);

  int32_t get_table_epochLeaf(const Catalog_Namespace::SessionInfo& parent_session_info,
                              const int32_t db_id,
                              const int32_t table_id);

  void set_table_epochLeaf(const Catalog_Namespace::SessionInfo& parent_session_info,
                           const int32_t db_id,
                           const int32_t table_id,
                           const int32_t new_epoch);

  std::vector<Catalog_Namespace::TableEpochInfo> getLeafTableEpochs(
      const Catalog_Namespace::SessionInfo& parent_session_info,
      const int32_t db_id,
      const int32_t table_id);

  void setLeafTableEpochs(
      const Catalog_Namespace::SessionInfo& parent_session_info,
      const int32_t db_id,
      const std::vector<Catalog_Namespace::TableEpochInfo>& table_epochs);

  void connect(const Catalog_Namespace::SessionInfo& parent_session_info,
               const std::string& user,
               const std::string& passwd,
               const std::string& dbname);

  void disconnect(const TSessionId session);

  void switch_database(const TSessionId session, const std::string& dbname);

  void clone_session(const TSessionId session1, const TSessionId session2);

  void interrupt(const TSessionId query_session, const TSessionId interrupt_session);

  void set_execution_mode(const TSessionId session, const TExecuteMode::type mode);

  size_t leafCount() const;

  void updateLeaves(
      const LeafHostInfo& new_leaf,
      const std::vector<std::shared_ptr<Catalog_Namespace::SessionInfo>>& sessions);

  void updateLeaf(const LeafHostInfo& host_info);

  std::vector<TServerStatus> getLeafStatus(TSessionId session);

  std::vector<std::vector<TTableMeta>> get_leaf_tables_meta(TSessionId session);
  TTableDetails get_specific_leaf_table_details(size_t leaf_indx,
                                                TSessionId session,
                                                std::string table_name);

  std::vector<TNodeMemoryInfo> getLeafMemoryInfo(
      TSessionId session,
      Data_Namespace::MemoryLevel memory_level);

  TClusterHardwareInfo getHardwareInfo(TSessionId session);

  void set_license_key_leaf(const std::string& key, const std::string& nonce);

  void clear_leaf_cpu_memory(const TSessionId session);

  void clear_leaf_gpu_memory(const TSessionId session);

  void set_cur_session(const TSessionId parent_session,
                       const std::string& start_time_str,
                       const std::string& label,
                       bool for_running_query_kernel);

  void invalidate_cur_session(const TSessionId parent_session,
                              const std::string& start_time_str,
                              const std::string& label,
                              bool for_running_query_kernel);

  std::vector<size_t> query_get_outer_fragment_counts(
      const Catalog_Namespace::SessionInfo& parent_session_info,
      std::string& sql_query);

  // For testing purposes only
  void setLeafClient(size_t index,
                     std::unique_ptr<PersistentLeafClient> client,
                     std::unique_ptr<PersistentLeafClient> client_no_timeout);

  // Workaround to disable distributed if the license disallows it.
  void clear() {
    leaves_.clear();
  }

 private:
  void updateLeaf(const LeafHostInfo& host_info,
                  const Catalog_Namespace::SessionInfo& parent_session_info);

  std::vector<TPendingQuery> startQueryOnLeaves(
      const Catalog_Namespace::SessionInfo& parent_session_info,
      const RelAlgDag& rel_alg_dag,
      const std::string& query_str,
      const std::string& query_start_time_str,
      const bool just_explain,
      std::vector<std::vector<size_t>> outer_fragment_indices = {});

  void broadcastResultSet(const ResultSet* result_set,
                          const int64_t subquery_id,
                          const bool is_final_subquery_result,
                          const TRowDescriptor& row_desc,
                          const std::vector<TPendingQuery>& pending_queries) const;

#ifdef HAVE_RENDERING
  std::vector<TPendingRenderQuery> startRenderOnLeaves(
      const ::QueryRenderer::RenderSession& render_session);
#endif  // HAVE_RENDERING

  struct Credentials {
    const std::string user;
    const std::string passwd;
    std::string dbname;
  };

  std::vector<TSessionId> getClientSessionIds(const TSessionId& sessionId);
  std::vector<TSessionId> getClientSessionIds(
      const Catalog_Namespace::SessionInfo& parent_session_info) {
    return getClientSessionIds(parent_session_info.get_session_id());
  }
  Credentials getSessionCredentials(
      const Catalog_Namespace::SessionInfo& parent_session_info);

  std::vector<std::unique_ptr<PersistentLeafClient>> leaves_;
  std::vector<std::unique_ptr<PersistentLeafClient>> leaves_no_timeout_;
  LeafSessionMap leaf_sessions_;  // map from aggregator session to leaf sessions
  std::unordered_map<TSessionId, Credentials> session_credentials_;
  heavyai::shared_mutex leaf_sessions_mutex_;
  std::mutex execution_mutex_;
  std::mutex pending_query_mutex_;
  bool executor_locked_;
};
