#include "PendingExecutionClosure.h"

#include <boost/algorithm/string/join.hpp>

using namespace Lock_Namespace;

PendingExecutionClosure::PendingExecutionClosure(
    const std::string& query_ra,
    const int64_t id,
    std::unique_ptr<RelAlgExecutor> ra_executor,
    const Catalog_Namespace::Catalog& cat,
    const RelAlgExecutionOptions& rel_alg_eo)
    : query_dag_(query_ra, cat, nullptr)
    , ra_(query_dag_.getRootNode())
    , id_(id)
    , crt_subquery_idx_(-1)
    , crt_query_step_idx_(-1)
    , ra_executor_(std::move(ra_executor))
    , rel_alg_eo_(rel_alg_eo)
    , col_range_cache_(ra_executor_->computeColRangesCache(ra_.get()))
    , string_dictionary_generations_(
          ra_executor_->computeStringDictionaryGenerations(ra_.get()))
    , table_generations_(ra_executor_->computeTableGenerations(ra_.get()))
    , query_ra_(query_ra)
    , cat(cat)
    , ed_seq_(RaExecutionSequence(ra_.get(), /*build_sequence=*/false)) {
  leaf_execution_cleanup_.reset(new ScopeGuard([this] {
    ra_executor_->getExecutor()->row_set_mem_owner_ = nullptr;
    ra_executor_->getExecutor()->lit_str_dict_proxy_ = nullptr;
    ra_executor_->getExecutor()->clearMetaInfoCache();
  }));
  ra_executor_->registerSubqueries(query_dag_.getSubqueries());
}

void PendingExecutionClosure::flush() {
  std::lock_guard<std::mutex> pending_queries_lock(pending_queries_mutex_);
  PendingExecutionClosure::flushWithExternalLock();
}

void PendingExecutionClosure::flushWithExternalLock() {
  if (!pending_queries_.empty()) {
    std::vector<std::string> orphaned_ids;
    for (const auto& kv : pending_queries_) {
      // We can't safely destroy a closure while it's still running since destruction
      // releases the execution mutex, need to wait for the execution to finish.
      std::lock_guard<std::mutex> current_step_lock(kv.second->current_step_mutex_);
      orphaned_ids.push_back(std::to_string(kv.first));
    }
    LOG(INFO) << "Orphaned queries " << boost::algorithm::join(orphaned_ids, ", ")
              << " cancelled, most likely because of an aggregator crash";
    decltype(pending_queries_)().swap(pending_queries_);
  }
}

PendingExecutionClosure* PendingExecutionClosure::create(
    const std::string& query_ra,
    std::unique_ptr<RelAlgExecutor> ra_executor,
    const Catalog_Namespace::Catalog& cat,
    const RelAlgExecutionOptions& rel_alg_eo) {
  std::lock_guard<std::mutex> pending_queries_lock(pending_queries_mutex_);
  PendingExecutionClosure::flushWithExternalLock();
  const auto it_ok = pending_queries_.emplace(
      pending_query_next_id_,
      std::unique_ptr<PendingExecutionClosure>(new PendingExecutionClosure(
          query_ra, pending_query_next_id_, std::move(ra_executor), cat, rel_alg_eo)));
  ++pending_query_next_id_;
  CHECK(it_ok.second);
  return (*it_ok.first).second.get();
}

FirstStepExecutionResult PendingExecutionClosure::executeNextStep(
    const int64_t query_id,
    const AggregatedColRange& col_ranges,
    const StringDictionaryGenerations& string_dictionary_generations,
    const TableGenerations& table_generations) {
  auto closure = getClosureById(query_id);
  try {
    const auto result = closure->executeNextStep(
        col_ranges, string_dictionary_generations, table_generations);
    if (result.is_outermost_query) {
      std::lock_guard<std::mutex> pending_queries_lock(pending_queries_mutex_);
      pending_queries_.erase(closure->id_);
    }
    return result;
  } catch (std::exception& err) {
    std::lock_guard<std::mutex> pending_queries_lock(pending_queries_mutex_);
    pending_queries_.erase(closure->id_);
    throw std::runtime_error(err.what());
  }
  CHECK(false);
  return {{std::make_shared<ResultSet>(std::vector<TargetInfo>{},
                                       ExecutorDeviceType::CPU,
                                       QueryMemoryDescriptor(),
                                       nullptr,
                                       nullptr),
           {}},
          MergeType::Union,
          0,
          false};
}

void PendingExecutionClosure::setCurrentSubqueryResult(
    const int64_t query_id,
    const std::shared_ptr<const ExecutionResult> result) {
  auto closure = getClosureById(query_id);
  closure->setCurrentSubqueryResult(result);
}

Executor* PendingExecutionClosure::getExecutor(const int64_t query_id) {
  auto closure = getClosureById(query_id);
  return closure->ra_executor_->getExecutor();
}

int64_t PendingExecutionClosure::getId() const {
  return id_;
}

const AggregatedColRange& PendingExecutionClosure::getColRangeCache() const {
  return col_range_cache_;
}

const StringDictionaryGenerations&
PendingExecutionClosure::getStringDictionaryGenerations() const {
  return string_dictionary_generations_;
}

const TableGenerations& PendingExecutionClosure::getTableGenerations() const {
  return table_generations_;
}

FirstStepExecutionResult PendingExecutionClosure::executeNextStep(
    const AggregatedColRange& col_ranges,
    const StringDictionaryGenerations& string_dictionary_generations,
    const TableGenerations& table_generations) {
  INJECT_TIMER(executeNextStep);
  std::lock_guard<std::mutex> current_step_lock(current_step_mutex_);

  // Take table locks before taking the executor lock
  TableStepLocks table_locks(query_ra_, cat);

  std::lock_guard<std::mutex> executor_lock(ra_executor_->getExecutor()->execute_mutex_);
  ++crt_subquery_idx_;
  if (crt_subquery_idx_ == 0) {
    ra_executor_->prepareLeafExecution(
        col_ranges, string_dictionary_generations, table_generations);
  }
  const auto subqueries = ra_executor_->getSubqueries();
  if (crt_subquery_idx_ < static_cast<ssize_t>(subqueries.size())) {
    // TODO(adb): extend the multi-step framework to subqueries
    const auto subquery_seq =
        RaExecutionSequence(subqueries[crt_subquery_idx_]->getRelAlg());
    CHECK(!subquery_seq.empty());
    VLOG(1) << "Executing subquery " << crt_subquery_idx_ << " : "
            << subquery_seq.getDescriptor(0)->getBody()->toString();
    return ra_executor_->executeRelAlgQuerySingleStep(
        subquery_seq, 0, rel_alg_eo_.co, rel_alg_eo_.eo, rel_alg_eo_.render_info);
  }
  ++crt_query_step_idx_;
  CHECK_GE(crt_subquery_idx_, static_cast<ssize_t>(subqueries.size()));

  auto crt_desc = ed_seq_.next();
  CHECK(crt_desc);
  CHECK_LT(crt_query_step_idx_, static_cast<ssize_t>(ed_seq_.size()));

  VLOG(1) << "Executing query step " << crt_query_step_idx_ << " : "
          << crt_desc->getBody()->toString();
  auto result =
      ra_executor_->executeRelAlgQuerySingleStep(ed_seq_,
                                                 static_cast<size_t>(crt_query_step_idx_),
                                                 rel_alg_eo_.co,
                                                 rel_alg_eo_.eo,
                                                 rel_alg_eo_.render_info);
  if (ed_seq_.executionFinished()) {
    VLOG(1) << "Finished executing query on leaf node.";
    result.is_outermost_query = true;
  } else {
    const auto next_step_id = ed_seq_.nextStepId(/*after_reduction=*/true);
    CHECK_GT(next_step_id, 0);
    for (ssize_t i = crt_query_step_idx_; i < next_step_id - 1; ++i) {
      ed_seq_.next();
      ++crt_query_step_idx_;
    }
    VLOG(1) << "Next query step to execute: " << crt_query_step_idx_ + 1;
  }
  return result;
}

void PendingExecutionClosure::setCurrentSubqueryResult(
    const std::shared_ptr<const ExecutionResult> result) {
  CHECK_GE(crt_subquery_idx_, 0);
  const auto subqueries = ra_executor_->getSubqueries();
  if (crt_subquery_idx_ < static_cast<ssize_t>(subqueries.size())) {
    subqueries[crt_subquery_idx_]->setExecutionResult(result);
  } else {
    auto crt_desc = ed_seq_.getDescriptor(crt_query_step_idx_);
    CHECK(crt_desc);
    auto ra_node = crt_desc->getBody();

    CHECK(result);
    // TODO(adb): can likely remove the owned vector since EdSequence sticks around
    step_results_owned_.push_back(result);
    const int temp_table_id = -(static_cast<int>(ra_node->getId()));
    VLOG(1) << "Received broadcast query result, adding for temp table " << temp_table_id;
    // Remove the existing query result and replace it with the broadcasted, aggregated
    // query result
    ra_executor_->eraseFromTemporaryTables(temp_table_id);
    ra_executor_->addTemporaryTable(temp_table_id, step_results_owned_.back()->getRows());
  }
}

PendingExecutionClosure* PendingExecutionClosure::getClosureById(const int64_t query_id) {
  PendingExecutionClosure* closure{nullptr};
  {
    std::lock_guard<std::mutex> pending_queries_lock(pending_queries_mutex_);
    const auto it = pending_queries_.find(query_id);
    if (it == pending_queries_.end()) {
      std::string orphaned_error{"Tried to retrieve orphaned query " +
                                 std::to_string(query_id)};
      LOG(ERROR) << orphaned_error;
      throw std::runtime_error(orphaned_error);
    }
    closure = it->second.get();
  }
  CHECK(closure);
  return closure;
}

std::unordered_map<int64_t, std::unique_ptr<PendingExecutionClosure>>
    PendingExecutionClosure::pending_queries_;
int64_t PendingExecutionClosure::pending_query_next_id_{0};
std::mutex PendingExecutionClosure::pending_queries_mutex_;
