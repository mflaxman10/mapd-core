#include "QueryRenderer/PendingRenderClosure.h"

#include <boost/algorithm/string/join.hpp>
#include <exception>

#include "GfxDriver/RenderError.h"
#include "QueryRenderManager.h"
#include "QueryRenderer/Interface/RenderQueryRunnerInterface.h"

namespace QueryRenderer {

PendingRenderClosure::PendingRenderClosure(
    const int64_t id,
    const int64_t node_idx,
    const std::shared_ptr<const RenderSession> render_session,
    RenderQueryRunnerUqPtr render_query_runner,
    QueryRenderManager* render_manager,
    const std::string& vega_json)
    : parsed_(false)
    , id_(id)
    , node_idx_(node_idx)
    , render_session_(std::move(render_session))
    , render_manager_(render_manager)
    , vega_json_(vega_json)
    , render_timer_(new RenderQueryExecuteTimer())
    , render_lock_(new std::lock_guard<std::mutex>(render_manager->render_mutex_)) {
  CHECK(render_manager_);
  CHECK(render_session);
  leaf_render_cleanup_.reset(new ScopeGuard(
      [this] { render_manager_->cleanupDistributedRender(*render_session_); }));

  render_manager_->setDistributedExecutionParamsInternal(render_session_,
                                                         std::move(render_query_runner),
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

  render_manager_->setDistributedMergeData(*render_session_, merged_data);
  if (!parsed_) {
    render_manager_->executeDistributedParseInternal(
        *render_session_, vega_json_, render_timer_);
    parsed_ = true;
  }

  CHECK(parsed_);
  auto merge_data = render_manager_->getDistributedMergeData(*render_session_);
  if (merge_data.size()) {
    return {std::move(merge_data), RenderRequestInfo()};
  }
  auto render_data =
      render_manager_->executeDistributedRenderInternal(*render_session_, render_timer_);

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

bool PendingRenderClosure::hasClosureById(const int64_t render_id) {
  std::lock_guard<std::mutex> pending_renders_lock(pending_renders_mutex_);
  return pending_renders_.find(render_id) != pending_renders_.end();
}

std::tuple<int64_t, std::shared_ptr<const RenderSession>, std::string>
PendingRenderClosure::getClosureDetailsById(const int64_t render_id) {
  std::lock_guard<std::mutex> pending_renders_lock(pending_renders_mutex_);
  auto itr = pending_renders_.find(render_id);
  RUNTIME_EX_ASSERT(
      itr != pending_renders_.end(),
      "Cannot find pending render closure with id " + std::to_string(render_id));

  return std::make_tuple(
      itr->second->node_idx_, itr->second->render_session_, itr->second->vega_json_);
}

PendingRenderClosure* PendingRenderClosure::create(
    const int64_t node_idx,
    const std::shared_ptr<const RenderSession> render_session,
    RenderQueryRunnerUqPtr render_query_runner,
    QueryRenderManager* render_manager,
    const std::string& vega_json,
    const int64_t requested_render_id) {
  CHECK(render_manager);

  std::lock_guard<std::mutex> pending_renders_lock(pending_renders_mutex_);
  PendingRenderClosure::flushWithExternalLock();

  int64_t render_id_to_use = pending_render_next_id_;
  if (requested_render_id >= 0) {
    RUNTIME_EX_ASSERT(
        pending_renders_.find(requested_render_id) == pending_renders_.end(),
        "Cannot use requested render id " + std::to_string(requested_render_id) +
            " for a new pending render closure. It is already in use.");
    render_id_to_use = requested_render_id;
  } else {
    pending_render_next_id_++;
  }
  const auto it_ok = pending_renders_.emplace(
      render_id_to_use,
      std::unique_ptr<PendingRenderClosure>(
          new PendingRenderClosure(render_id_to_use,
                                   node_idx,
                                   std::move(render_session),
                                   std::move(render_query_runner),
                                   render_manager,
                                   vega_json)));
  CHECK(it_ok.second);
  return (*it_ok.first).second.get();
}

ExecuteStepResult PendingRenderClosure::executeNextStep(const int64_t render_id,
                                                        const AggDataMap& merged_data) {
  auto closure = getClosureById(render_id);
  try {
    auto result = closure->executeNextStep(merged_data);
    if (result.finished()) {
      std::lock_guard<std::mutex> pending_renders_lock(pending_renders_mutex_);
      pending_renders_.erase(closure->id_);
    }
    return result;
  } catch (...) {
    std::lock_guard<std::mutex> pending_renders_lock(pending_renders_mutex_);
    pending_renders_.erase(closure->id_);
    std::rethrow_exception(std::current_exception());
  }
  return {};
}

PendingRenderClosure* PendingRenderClosure::getClosureById(const int64_t render_id) {
  PendingRenderClosure* closure{nullptr};
  {
    std::lock_guard<std::mutex> pending_renders_lock(pending_renders_mutex_);
    const auto it = pending_renders_.find(render_id);
    RUNTIME_EX_ASSERT(
        it != pending_renders_.end(),
        "Unable to retrieve pending render query with id: " + std::to_string(render_id));
    closure = it->second.get();
  }
  CHECK(closure);
  return closure;
}

std::unordered_map<int64_t, std::unique_ptr<PendingRenderClosure>>
    PendingRenderClosure::pending_renders_;
int64_t PendingRenderClosure::pending_render_next_id_;
std::mutex PendingRenderClosure::pending_renders_mutex_;

}  // namespace QueryRenderer
