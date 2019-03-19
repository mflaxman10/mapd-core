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

/*
 * File:   MapDDistributedHandler.h
 * Author: Chris Root
 *
 * Created on Nov 6, 2017, 10:00 AM
 */

#ifndef MAPDDISTRIBUTEDHANDLER_H_
#define MAPDDISTRIBUTEDHANDLER_H_

#include "../MapDHandler.h"

#include "DataMgr/LockMgr.h"
using namespace Lock_Namespace;

class MapDAggHandler {
 public:
  ~MapDAggHandler() {}

 private:
  MapDAggHandler(MapDHandler* mapd_handler) : mapd_handler_(mapd_handler) {
    CHECK(mapd_handler_ && mapd_handler_->leaf_aggregator_.leafCount() > 0);
  }

  void cluster_execute(TQueryResult& _return,
                       const Catalog_Namespace::SessionInfo& session_info,
                       const std::string& query_str,
                       const bool column_format,
                       const std::string& nonce,
                       const int32_t first_n,
                       const int32_t at_most_n,
                       const MapDParameters& mapd_parameters);

  MapDHandler* mapd_handler_;
  friend class MapDHandler;
  mapd_shared_mutex leafFlowMutex_;
};

class MapDLeafHandler {
 public:
  ~MapDLeafHandler() {}

 private:
  MapDLeafHandler(MapDHandler* mapd_handler) : mapd_handler_(mapd_handler) {
    CHECK(g_cluster && mapd_handler_ && mapd_handler_->leaf_aggregator_.leafCount() == 0);
  }

  void check_table_consistency(TTableMeta& _return,
                               const TSessionId& session,
                               const int32_t table_id);

  void start_query(TPendingQuery& _return,
                   const TSessionId& session,
                   const std::string& query_ra,
                   const bool just_explain);

  void execute_first_step(TStepResult& _return, const TPendingQuery& pending_query);

  void broadcast_serialized_rows(const std::string& serialized_rows,
                                 const TRowDescriptor& row_desc,
                                 const int64_t uncompressed_size,
                                 const TQueryId query_id);

  void flush_queue();

  std::unique_ptr<mapd_unique_lock<mapd_shared_mutex>> chkptlLock;
  std::unique_ptr<mapd_shared_lock<mapd_shared_mutex>> executeReadLock;
  std::unique_ptr<std::vector<std::shared_ptr<VLock>>> readUpdateDeleteLocks;

  MapDHandler* mapd_handler_;
  friend class MapDHandler;
};

#endif /* MAPDDISTRIBUTEDHANDLER_H_ */
