/*
 * @file    PendingRenderClosure.h
 * @author  Chris Root <chris@mapd.com>
 * @brief   Keeps track of current render execution state,
 *          needed for lock-step distributed rendering. Based on
 *          PendingExecutionClosure.h
 *
 * Copyright (c) 2016 MapD Technologies, Inc.  All rights reserved.
 */
#pragma once

#include <mutex>

#include "QueryRenderer/Interface/AggDataTypes.h"
#include "QueryRenderer/Interface/RenderQueryRunnerInterface.h"
#include "QueryRenderer/Interface/RenderRequestInfo.h"
#include "QueryRenderer/Interface/RenderSessionKey.h"
#include "QueryRenderer/RenderSession.h"
#include "Shared/scope.h"

namespace QueryRenderer {

// TODO(croot): this forward decl can be removed and QueryRenderManager.h included up top
// when full queryengine/queryrenderer codependency is separated.
class QueryRenderManager;

struct ExecuteStepResult {
  const AggDataMap merge_data;
  RenderRequestInfo render_request_info;

  bool finished() const { return !merge_data.size(); }
};

class PendingRenderClosure {
 public:
  static bool hasClosureById(const int64_t render_id);

  static const PendingRenderClosure& getClosureById(const int64_t render_id);

  static PendingRenderClosure* create(const int64_t node_idx,
                                      const RenderSession& render_session,
                                      RenderQueryRunnerUqPtr render_query_runner,
                                      QueryRenderManager* render_manager,
                                      const std::string& vega_json,
                                      const int64_t requested_render_id = -1);

  static ExecuteStepResult executeNextStep(const int64_t render_id,
                                           const AggDataMap& merged_data);

  int64_t getId() const;

  int64_t getNodeIdx() const { return node_idx_; }
  const RenderSession& getRenderSession() const { return render_session_; }
  const std::string& getVegaJSON() const { return vega_json_; }

 private:
  static void flushWithExternalLock();
  PendingRenderClosure(const int64_t id,
                       const int64_t node_idx,
                       const RenderSession& render_session,
                       RenderQueryRunnerUqPtr render_query_runner,
                       QueryRenderManager* render_manager,
                       const std::string& vega_json);

  ExecuteStepResult executeNextStep(const AggDataMap& merged_data);

  bool parsed_;
  const int64_t id_;
  const int64_t node_idx_;
  const RenderSession& render_session_;
  QueryRenderManager* render_manager_;
  std::string vega_json_;
  std::shared_ptr<RenderQueryExecuteTimer> render_timer_;
  std::unique_ptr<std::lock_guard<std::mutex>> render_lock_;
  std::unique_ptr<ScopeGuard> leaf_render_cleanup_;
  std::mutex current_step_mutex_;  // a closure cannot be safely destroyed during
                                   // executeNextRenderStep

  static PendingRenderClosure* getClosurePtrById(const int64_t render_id);
  static std::unordered_map<int64_t, std::unique_ptr<PendingRenderClosure>>
      pending_renders_;
  static int64_t pending_render_next_id_;
  static std::mutex pending_renders_mutex_;
};

}  // namespace QueryRenderer
