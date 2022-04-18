/*
 * Copyright 2020 OmniSci, Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#ifndef PERSISTENTLEAFCLIENT_H
#define PERSISTENTLEAFCLIENT_H

#include "../AggregatedResult.h"
#include "DataMgr/MemoryLevel.h"
#include "LeafHostInfo.h"
#include "QueryEngine/TargetMetaInfo.h"
#include "Shared/ThriftClient.h"
#include "Shared/heavyai_shared_mutex.h"
#include "gen-cpp/Heavy.h"

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

class HeavyClient;
class ResultSet;
class Executor;
class RenderInfo;

class PersistentLeafClient {
 public:
  PersistentLeafClient(const LeafHostInfo& leaf_host,
                       const bool with_timeout,
                       const int32_t id,
                       const int32_t num_leaves) noexcept;
  virtual ~PersistentLeafClient() = default;

  const LeafHostInfo& get_leaf_host() const;
  void update_leaf_host(const LeafHostInfo& leaf_host);

  TSessionId connect(const std::string& user,
                     const std::string& passwd,
                     const std::string& dbname);
  void disconnect(const TSessionId session);
  void switch_database(const TSessionId& session, const std::string& dbname);
  TSessionId clone_session(const TSessionId session);
  void interrupt(const TSessionId query_session, const TSessionId interrupt_session);
  void start_query(TPendingQuery& _return,
                   const TSessionId leaf_session,
                   const TSessionId parent_session,
                   const std::string& query_ra,
                   const std::string& start_time_str,
                   const bool just_explain,
                   std::vector<size_t> outer_fragment_indices);
  void execute_query_step(TStepResult& _return,
                          const TPendingQuery& pending_query,
                          const TSubqueryId subquery_id,
                          const std::string& start_time_str);
  void broadcast_serialized_rows(const TSerializedRows& serialized_rows,
                                 const TRowDescriptor& row_desc,
                                 const TQueryId query_id,
                                 const TSubqueryId subquery_id,
                                 const bool is_final_subquery_result);
  virtual void insert_data(const TSessionId session,
                           const TInsertData& thrift_insert_data);
  void insert_chunks(const TSessionId session, const TInsertChunks& thrift_insert_chunks);
  virtual void checkpoint(const TSessionId session, const int32_t table_id);
  int32_t get_table_epoch(const TSessionId session,
                          const int32_t db_id,
                          const int32_t table_id);
  void set_table_epoch(const TSessionId session,
                       const int32_t db_id,
                       const int32_t table_id,
                       const int32_t new_epoch);

  std::vector<TTableEpochInfo> get_table_epochs(const TSessionId session,
                                                const int32_t db_id,
                                                const int32_t table_id);

  void set_table_epochs(const TSessionId session,
                        const int32_t db_id,
                        std::vector<TTableEpochInfo> table_epochs);

  void start_render_query(TPendingRenderQuery& _return,
                          const TSessionId& session,
                          const int64_t widget_id,
                          const int16_t node_idx,
                          const std::string& vega_json);
  void execute_next_render_step(TRenderStepResult& _return,
                                const TPendingRenderQuery& pending_render,
                                const TRenderAggDataMap& merged_data);
  void get_result_row_for_pixel(
      TPixelTableRowResult& _return,
      const TSessionId session,
      const int64_t widget_id,
      const TPixel& pixel,
      const std::map<std::string, std::vector<std::string>>& table_col_names,
      const bool column_format,
      const int32_t pixel_radius,
      const std::string& nonce);

  virtual void sql_execute(TQueryResult& _return,
                           const TSessionId session,
                           const std::string& query_str,
                           const bool column_format,
                           const std::string& nonce);
  void set_execution_mode(const TSessionId session, const TExecuteMode::type mode);

  std::vector<TServerStatus> get_leaf_status(const TSessionId session);

  std::vector<TTableMeta> get_leaf_tables_meta(const TSessionId session);

  TTableDetails get_leaf_table_details(const TSessionId session, std::string tableName);

  std::vector<TNodeMemoryInfo> get_Leaf_memory(
      const TSessionId session,
      const Data_Namespace::MemoryLevel memory_level);

  TClusterHardwareInfo get_hardware_info(const TSessionId);

  TTableMeta check_table_consistency(const TSessionId, const int32_t table_id);

  void clear_cpu_memory(const TSessionId session);

  void clear_gpu_memory(const TSessionId session);

  void set_cur_session(const TSessionId parent_session,
                       const TSessionId leaf_session,
                       const std::string& start_time_str,
                       const std::string& label,
                       bool for_running_query_kernel);

  void invalidate_cur_session(const TSessionId parent_session,
                              const TSessionId leaf_session,
                              const std::string& start_time_str,
                              const std::string& label,
                              bool for_running_query_kernel);

  TLicenseInfo set_license_key(const std::string& key, const std::string& nonce);

  size_t query_get_outer_fragment_count(const TSessionId sessionId,
                                        const std::string& sql_query);

 private:
  std::unique_ptr<HeavyClient> getClient();

  std::shared_ptr<ThriftClientConnection> connMgr_;

  LeafHostInfo leaf_host_;
  const bool with_timeout_;
  const int32_t leaf_id_;     // Identifier of this leaf in the cluster.
  const int32_t num_leaves_;  // Total number of leaves in the cluster.
};

#endif  // PERSISTENTLEAFCLIENT_H
