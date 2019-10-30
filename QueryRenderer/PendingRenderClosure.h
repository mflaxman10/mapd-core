/*
 * @file    PendingRenderClosure.h
 * @author  Chris Root <chris@mapd.com>
 * @brief   Keeps track of current render execution state,
 *          needed for lock-step distributed rendering. Based on
 *          PendingExecutionClosure.h
 *
 * Copyright (c) 2016 MapD Technologies, Inc.  All rights reserved.
 */
#ifndef QUERYRENDERER_PENDINGRENDERCLOSURE_H_
#define QUERYRENDERER_PENDINGRENDERCLOSURE_H_

#include <QueryEngine/PendingExecutionClosure.h>
#include <QueryEngine/RelAlgExecutor.h>
#include "QueryRenderer/Interface/AggDataTypes.h"
#include "QueryRenderer/Interface/RenderQueryCallbackTypes.h"
#include "QueryRenderer/Interface/RenderRequestInfo.h"
#include "QueryRenderer/Interface/RenderSession.h"
#include "Utils/AnyDataType.h"

namespace QueryRenderer {

struct ExecuteStepResult {
  const AggDataMap merge_data;
  RenderRequestInfo render_request_info;

  bool finished() const { return !merge_data.size(); }
};

class PendingRenderClosure {
 public:
  using PendingQueryParseCB =
      std::function<RenderQueryParseData(const Catalog_Namespace::SessionInfo&,
                                         RenderInfo*,
                                         RenderQueryExecuteTimer&,
                                         Executor*,
                                         const std::string&,
                                         const ::QueryRenderer::JSONLocation*,
                                         const RenderQueryOptions&,
                                         const RenderQuerySpecialtyType)>;

  using PendingQueryExecCB =
      std::function<RenderQueryExecuteData(const Catalog_Namespace::SessionInfo&,
                                           RenderInfo*,
                                           RenderQueryExecuteTimer&,
                                           Executor*,
                                           const std::string&,
                                           const ::QueryRenderer::JSONLocation*,
                                           const RenderQueryOptions&,
                                           const RenderQuerySpecialtyType,
                                           const bool force_noninsitu_render)>;

  static bool hasClosureById(const int64_t render_id);

  static std::tuple<int64_t, std::shared_ptr<const RenderSession>, std::string>
  getClosureDetailsById(const int64_t render_id);

  static PendingRenderClosure* create(const int64_t node_idx,
                                      std::unique_ptr<RelAlgExecutor>& ra_executor,
                                      QueryRenderManager* render_manager,
                                      const std::string& vega_json,
                                      std::unique_ptr<RenderInfo>& render_info,
                                      PendingQueryParseCB query_parse_cb,
                                      PendingQueryExecCB query_exec_cb,
                                      const int64_t requested_render_id = -1);

  static ExecuteStepResult executeNextStep(const int64_t render_id,
                                           const AggDataMap& merged_data);

  int64_t getId() const;

 private:
  static void flushWithExternalLock();
  PendingRenderClosure(const int64_t id,
                       const int64_t node_idx,
                       std::unique_ptr<RelAlgExecutor>& ra_executor,
                       QueryRenderManager* render_manager,
                       const std::string& vega_json,
                       std::unique_ptr<RenderInfo>& render_info,
                       PendingQueryParseCB query_parse_cb,
                       PendingQueryExecCB query_exec_cb);

  ExecuteStepResult executeNextStep(const AggDataMap& merged_data);

  bool parsed_;
  const int64_t id_;
  const int64_t node_idx_;
  std::unique_ptr<RelAlgExecutor> ra_executor_;
  QueryRenderManager* render_manager_;
  std::string vega_json_;
  std::shared_ptr<RenderQueryExecuteTimer> render_timer_;
  std::unique_ptr<RenderInfo> render_info_;
  PendingQueryParseCB query_parse_cb_;
  PendingQueryExecCB query_exec_cb_;
  std::unique_ptr<std::lock_guard<std::mutex>> render_lock_;
  std::unique_ptr<ScopeGuard> leaf_render_cleanup_;
  std::mutex current_step_mutex_;  // a closure cannot be safely destroyed during
                                   // executeNextRenderStep

  static PendingRenderClosure* getClosureById(const int64_t render_id);
  static std::unordered_map<int64_t, std::unique_ptr<PendingRenderClosure>>
      pending_renders_;
  static int64_t pending_render_next_id_;
  static std::mutex pending_renders_mutex_;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_PENDINGRENDERCLOSURE_H_
