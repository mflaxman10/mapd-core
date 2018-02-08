/*
 * Copyright 2017 MapD Technologies, Inc.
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

#ifndef LEAFAGGREGATOR_H
#define LEAFAGGREGATOR_H

#include "LeafHostInfo.h"
#include "../AggregatedResult.h"
#include "PersistentLeafClient.h"
#include "QueryEngine/TargetMetaInfo.h"
#include "Shared/mapd_shared_mutex.h"
#include "DataMgr/MemoryLevel.h"

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

class MapDClient;
class ResultSet;
class Executor;
class RenderInfo;

namespace Catalog_Namespace {
class SessionInfo;
}  // Catalog_Namespace

namespace QueryRenderer {
class QueryRenderManager;
}  // namespace QueryRenderer

struct ExecutionOptions;

class LeafAggregator {
 public:
  LeafAggregator(const std::vector<LeafHostInfo>& leaves);

  AggregatedResult execute(Executor* executor,
                           const Catalog_Namespace::SessionInfo& parent_session_info,
                           const std::string& query_ra,
                           const ExecutionOptions& eo,
                           RenderInfo* render_info = nullptr);

#ifdef HAVE_RENDERING
  QueryRenderer::RenderRequestInfo render(const Catalog_Namespace::SessionInfo& parent_session_info,
                                          const int64_t widget_id,
                                          const std::string& vega_json,
                                          const std::string& nonce,
                                          Executor* executor,
                                          QueryRenderer::QueryRenderManager* render_manager,
                                          RenderInfo* render_info,
                                          QueryRenderer::QueryParseCB query_parse_func,
                                          QueryRenderer::QueryExecCB query_exec_func,
                                          const int compress_level = -1,
                                          const bool do_hit_test = false,
                                          const bool do_depth_test = false);
#endif  // HAVE_RENDERING

  TPixelTableRowResult getResultRowForPixel(const Catalog_Namespace::SessionInfo& parent_session_info,
                                            const int64_t widget_id,
                                            const TPixel& pixel,
                                            const std::map<std::string, std::vector<std::string>>& table_col_names,
                                            const bool column_format,
                                            const int32_t pixelRadius);

  // Used for DDL statements
  std::vector<TQueryResult> forwardQueryToLeaves(const Catalog_Namespace::SessionInfo& parent_session_info,
                                                 const std::string& query_str);

  TQueryResult forwardQueryToLeaf(const Catalog_Namespace::SessionInfo& parent_session_info,
                                  const std::string& query_str,
                                  const size_t leaf_idx);

  void insertDataToLeaf(const Catalog_Namespace::SessionInfo& parent_session_info,
                        const size_t leaf_idx,
                        const TInsertData& thrift_insert_data);

  void checkpointLeaf(const Catalog_Namespace::SessionInfo& parent_session_info,
                      const int32_t db_id,
                      const int32_t table_id);

  int32_t get_table_epochLeaf(const Catalog_Namespace::SessionInfo& parent_session_info,
                              const int32_t db_id,
                              const int32_t table_id);

  void set_table_epochLeaf(const Catalog_Namespace::SessionInfo& parent_session_info,
                           const int32_t db_id,
                           const int32_t table_id,
                           const int32_t new_epoch);

  void connect(const Catalog_Namespace::SessionInfo& parent_session_info,
               const std::string& user,
               const std::string& passwd,
               const std::string& dbname);

  void disconnect(const TSessionId session);

  void interrupt(const TSessionId session);

  void set_execution_mode(const TSessionId session, const TExecuteMode::type mode);

  size_t leafCount() const;

  std::vector<TServerStatus> getLeafStatus(TSessionId session);

  std::vector<TNodeMemoryInfo> getLeafMemoryInfo(TSessionId session, Data_Namespace::MemoryLevel memory_level);

  TClusterHardwareInfo getHardwareInfo(TSessionId session);

 private:
  std::vector<TPendingQuery> startQueryOnLeaves(const Catalog_Namespace::SessionInfo& parent_session_info,
                                                const std::string& query_ra,
                                                const bool just_explain);

  void broadcastResultSet(const ResultSet* result_set,
                          const TRowDescriptor& row_desc,
                          const std::vector<TPendingQuery>& pending_queries) const;

  std::vector<TPendingRenderQuery> startRenderOnLeaves(const Catalog_Namespace::SessionInfo& parent_session_info,
                                                       const int64_t widget_id,
                                                       const std::string& vega_json);

  typedef std::map<TSessionId, std::vector<TSessionId>> SessionMap;

  SessionMap::iterator getSessionIterator(const TSessionId session);

  struct Credentials {
    const std::string user;
    const std::string passwd;
    const std::string dbname;
  };

  std::vector<std::unique_ptr<PersistentLeafClient>> leaves_;
  std::vector<std::unique_ptr<PersistentLeafClient>> leaves_no_timeout_;
  SessionMap leaf_sessions_;  // map from aggregator session to leaf sessions
  std::unordered_map<TSessionId, Credentials> session_credentials_;
  mapd_shared_mutex leaf_sessions_mutex_;
  std::mutex execution_mutex_;
};

#endif  // LEAFAGGREGATOR_H
