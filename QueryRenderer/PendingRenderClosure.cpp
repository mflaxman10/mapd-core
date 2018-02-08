#include "PendingRenderClosure.h"
#include "QueryRenderManager.h"

namespace QueryRenderer {

PendingRenderClosure::PendingRenderClosure(const int64_t id,
                                           const int64_t node_idx,
                                           std::unique_ptr<RelAlgExecutor>& ra_executor,
                                           const Catalog_Namespace::SessionInfo& session_info,
                                           QueryRenderManager* render_manager,
                                           const std::string& vega_json,
                                           std::unique_ptr<RenderInfo>& render_info,
                                           PendingQueryParseCB query_parse_cb,
                                           PendingQueryExecCB query_exec_cb)
    : parsed_(false),
      id_(id),
      node_idx_(node_idx),
      ra_executor_(std::move(ra_executor)),
      session_info_(std::move(session_info)),
      render_manager_(render_manager),
      vega_json_(vega_json),
      render_timer_(new RenderQueryExecuteTimer()),
      render_info_(std::move(render_info)),
      query_parse_cb_(query_parse_cb),
      query_exec_cb_(query_exec_cb),
      render_lock_(new std::lock_guard<std::mutex>(render_manager->_renderMtx)) {
  CHECK(render_manager_ && render_info_);
  leaf_render_cleanup_.reset(new ScopeGuard([this] {
    render_manager_->_cleanupDistributedRender(render_info_->session_id, render_info_->render_widget_id);
  }));

  auto my_parse_cb = std::bind(query_parse_cb_,
                               session_info_,
                               render_info_.get(),
                               std::placeholders::_1,
                               std::placeholders::_2,
                               std::placeholders::_3,
                               std::placeholders::_4,
                               std::placeholders::_5);

  auto my_exec_cb = std::bind(query_exec_cb_,
                              session_info_,
                              render_info_.get(),
                              std::placeholders::_1,
                              std::placeholders::_2,
                              std::placeholders::_3,
                              std::placeholders::_4,
                              std::placeholders::_5);

  render_manager_->_setDistributedExecutionParamsInternal(render_info_->session_id,
                                                          render_info_->render_widget_id,
                                                          ra_executor_->getExecutor(),
                                                          my_parse_cb,
                                                          my_exec_cb,
                                                          render_timer_,
                                                          node_idx_,
                                                          true,
                                                          false);
}

int64_t PendingRenderClosure::getId() const {
  return id_;
}

ExecuteStepResult PendingRenderClosure::executeNextStep(const AggDataMap& merged_data) {
  std::lock_guard<std::mutex> current_step_lock(current_step_mutex_);

  render_manager_->_setDistributedMergeData(render_info_->session_id, render_info_->render_widget_id, merged_data);
  if (!parsed_) {
    render_manager_->_executeDistributedParseInternal(
        render_info_->session_id, render_info_->render_widget_id, vega_json_, render_info_.get(), render_timer_);
    parsed_ = true;
  }

  CHECK(parsed_);
  auto merge_data = render_manager_->_getDistributedMergeData(render_info_->session_id, render_info_->render_widget_id);
  if (merge_data.size()) {
    return {std::move(merge_data), RenderRequestInfo()};
  }
  auto render_data = render_manager_->_executeDistributedRenderInternal(
      render_info_->session_id, render_info_->render_widget_id, render_timer_);

  return {AggDataMap(), std::move(render_data)};
}

void PendingRenderClosure::flushWithExternalLock() {
  if (!pending_renders_.empty()) {
    std::vector<std::string> orphaned_ids;
    for (const auto& kv : pending_renders_) {
      // We can't safely destroy a closure while it's still running since destruction
      // releases the execution mutex, need to wait for the execution to finish.
      std::lock_guard<std::mutex> current_step_lock(kv.second->current_step_mutex_);
      orphaned_ids.push_back(std::to_string(kv.first));
    }
    LOG(INFO) << "Orphaned renders " << boost::algorithm::join(orphaned_ids, ", ")
              << " cancelled, most likely because of an aggregator crash";
    decltype(pending_renders_)().swap(pending_renders_);
  }
}

PendingRenderClosure* PendingRenderClosure::create(const int64_t node_idx,
                                                   std::unique_ptr<RelAlgExecutor>& ra_executor,
                                                   const Catalog_Namespace::SessionInfo& session_info,
                                                   QueryRenderManager* render_manager,
                                                   const std::string& vega_json,
                                                   std::unique_ptr<RenderInfo>& render_info,
                                                   PendingQueryParseCB query_parse_cb,
                                                   PendingQueryExecCB query_exec_cb) {
  CHECK(render_manager && render_info);

  std::lock_guard<std::mutex> pending_renders_lock(pending_renders_mutex_);
  PendingRenderClosure::flushWithExternalLock();
  const auto it_ok =
      pending_renders_.emplace(pending_render_next_id_,
                               std::unique_ptr<PendingRenderClosure>(new PendingRenderClosure(pending_render_next_id_,
                                                                                              node_idx,
                                                                                              ra_executor,
                                                                                              session_info,
                                                                                              render_manager,
                                                                                              vega_json,
                                                                                              render_info,
                                                                                              query_parse_cb,
                                                                                              query_exec_cb)));
  ++pending_render_next_id_;
  CHECK(it_ok.second);
  return (*it_ok.first).second.get();
}

ExecuteStepResult PendingRenderClosure::executeNextStep(const int64_t render_id, const AggDataMap& merged_data) {
  auto closure = getClosureById(render_id);
  try {
    auto result = closure->executeNextStep(merged_data);
    if (result.finished()) {
      std::lock_guard<std::mutex> pending_renders_lock(pending_renders_mutex_);
      pending_renders_.erase(closure->id_);
    }
    return result;
  } catch (std::exception& err) {
    std::lock_guard<std::mutex> pending_renders_lock(pending_renders_mutex_);
    pending_renders_.erase(closure->id_);
    throw std::runtime_error(err.what());
  }
  return {};
}

PendingRenderClosure* PendingRenderClosure::getClosureById(const int64_t render_id) {
  PendingRenderClosure* closure{nullptr};
  {
    std::lock_guard<std::mutex> pending_renders_lock(pending_renders_mutex_);
    const auto it = pending_renders_.find(render_id);
    RUNTIME_EX_ASSERT(it != pending_renders_.end(),
                      "Unable to retrieve pending render query with id: " + std::to_string(render_id));
    closure = it->second.get();
  }
  CHECK(closure);
  return closure;
}

std::unordered_map<int64_t, std::unique_ptr<PendingRenderClosure>> PendingRenderClosure::pending_renders_;
int64_t PendingRenderClosure::pending_render_next_id_;
std::mutex PendingRenderClosure::pending_renders_mutex_;

}  // namespace QueryRenderer
