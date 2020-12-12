#include "PendingExecutionClosure.h"

#include <boost/algorithm/string/join.hpp>

#include "QueryEngine/RelAlgVisitor.h"

PendingExecutionClosure::PendingExecutionClosure(
    const int64_t id,
    std::unique_ptr<RelAlgExecutor> ra_executor,
    const Catalog_Namespace::Catalog& cat,
    const RelAlgExecutionOptions& rel_alg_eo)
    : id_(id)
    , crt_subquery_idx_(-1)
    , crt_query_step_idx_(-1)
    , ra_executor_(std::move(ra_executor))
    , rel_alg_eo_(rel_alg_eo)
    , col_range_cache_(ra_executor_->computeColRangesCache())
    , string_dictionary_generations_(ra_executor_->computeStringDictionaryGenerations())
    , table_generations_(ra_executor_->computeTableGenerations())
    , cat(cat) {
  leaf_execution_cleanup_.reset(new ScopeGuard([this] {
    ra_executor_->getExecutor()->row_set_mem_owner_ = nullptr;
    ra_executor_->getExecutor()->clearMetaInfoCache();
  }));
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
    std::unique_ptr<RelAlgExecutor> ra_executor,
    const Catalog_Namespace::Catalog& cat,
    const RelAlgExecutionOptions& rel_alg_eo) {
  std::lock_guard<std::mutex> pending_queries_lock(pending_queries_mutex_);
  PendingExecutionClosure::flushWithExternalLock();
  const auto it_ok = pending_queries_.emplace(
      pending_query_next_id_,
      std::unique_ptr<PendingExecutionClosure>(new PendingExecutionClosure(
          pending_query_next_id_, std::move(ra_executor), cat, rel_alg_eo)));
  ++pending_query_next_id_;
  CHECK(it_ok.second);
  return (*it_ok.first).second.get();
}

QueryStepExecutionResult PendingExecutionClosure::executeQueryStep(
    const int64_t query_id,
    const int64_t subquery_id,
    const std::string& parent_session_id,
    const AggregatedColRange& col_ranges,
    const StringDictionaryGenerations& string_dictionary_generations,
    const TableGenerations& table_generations) {
  auto closure = getClosureById(query_id);
  try {
    const auto result = closure->executeNextStep(parent_session_id,
                                                 subquery_id,
                                                 col_ranges,
                                                 string_dictionary_generations,
                                                 table_generations);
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
                                       nullptr,
                                       0,
                                       0),
           {}},
          MergeType::Union,
          0,
          false};
}

void PendingExecutionClosure::setStepResultForQuery(
    const int64_t query_id,
    const int64_t subquery_id,
    const bool is_final_subquery_result,
    const std::shared_ptr<const ExecutionResult> result) {
  auto closure = getClosureById(query_id);
  closure->setStepResult(subquery_id, is_final_subquery_result, result);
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

QueryStepExecutionResult PendingExecutionClosure::executeNextStep(
    const std::string& parent_session_id,
    const int64_t subquery_id,
    const AggregatedColRange& col_ranges,
    const StringDictionaryGenerations& string_dictionary_generations,
    const TableGenerations& table_generations) {
  INJECT_TIMER(executeNextStep);
  std::lock_guard<std::mutex> current_step_lock(current_step_mutex_);

  // Take table locks before taking the executor lock
  TableStepLocks table_locks(ra_executor_->getRootRelAlgNode(), cat);
  auto executor = ra_executor_->getExecutor();
  {
    mapd_unique_lock<mapd_shared_mutex> session_write_lock(executor->getSessionLock());
    auto submitted_time = std::chrono::system_clock::now();
    auto query_str = "STEP-" + std::to_string(crt_query_step_idx_);
    executor->addToQuerySessionList(parent_session_id,
                                    query_str,
                                    submitted_time,
                                    executor->executor_id_,
                                    "RUNNING",
                                    session_write_lock);
    executor->setCurrentQuerySession(parent_session_id, session_write_lock);
    session_write_lock.unlock();
  }

  ScopeGuard clearRuntimeInterruptStatus = [&] {
    // reset the runtime query interrupt status
    if (g_enable_runtime_query_interrupt) {
      mapd_unique_lock<mapd_shared_mutex> session_write_lock(
          executor->executor_session_mutex_);
      executor->invalidateRunningQuerySession(session_write_lock);
      executor->removeFromQuerySessionList(parent_session_id, session_write_lock);
      session_write_lock.unlock();
      executor->resetInterrupt();
      VLOG(1) << "RESET runtime query interrupt status of Executor " << this;
    }
  };

  if (crt_subquery_idx_ == -1 && crt_query_step_idx_ == -1) {
    ra_executor_->prepareLeafExecution(
        col_ranges, string_dictionary_generations, table_generations);
  }
  const auto subqueries = ra_executor_->getSubqueries();
  CHECK_LT(static_cast<int32_t>(subqueries.size()), std::numeric_limits<int32_t>::max());

  // check to see if we need to setup a new execution sequence (for a new subquery or the
  // main query)
  if (crt_subquery_idx_ != subquery_id) {
    // new query, reset the query infos
    crt_subquery_idx_ = subquery_id;
    if (crt_subquery_idx_ >= 0) {
      // new subquery
      const auto subquery_idx = static_cast<size_t>(crt_subquery_idx_);
      CHECK_LT(subquery_idx, subqueries.size());
      auto subquery = subqueries[subquery_idx];
      ed_seq_ = std::make_unique<RaExecutionSequence>(subquery->getRelAlg(), false);
    }
    crt_query_step_idx_ = -1;
  }
  if (crt_subquery_idx_ == -1 && crt_query_step_idx_ == -1) {
    // start of the main query, reset the sequence
    ed_seq_ = std::make_unique<RaExecutionSequence>(&ra_executor_->getRootRelAlgNode(),
                                                    /*build_sequence=*/false);
  }
  CHECK(ed_seq_);

  // execute the next query step for the current sequence
  ++crt_query_step_idx_;
  auto crt_desc = ed_seq_->next();
  CHECK(crt_desc);
  CHECK_LT(crt_query_step_idx_, static_cast<int32_t>(ed_seq_->size()));

  VLOG(1) << "Executing query step " << crt_query_step_idx_ << " for sequence "
          << crt_subquery_idx_ << " : " << crt_desc->getBody()->toString();
  auto result =
      ra_executor_->executeRelAlgQuerySingleStep(*ed_seq_,
                                                 static_cast<size_t>(crt_query_step_idx_),
                                                 rel_alg_eo_.co,
                                                 rel_alg_eo_.eo,
                                                 rel_alg_eo_.render_info);
  if (rel_alg_eo_.eo.just_explain) {
    VLOG(1) << "Query is explain only, marking execution finished.";
    result.is_outermost_query = true;
    return result;
  }
  if (ed_seq_->executionFinished()) {
    if (crt_subquery_idx_ >= 0) {
      return result;
    }
    // only set outermost query on non-subquery sequences
    VLOG(1) << "Finished executing query on leaf node.";
    result.is_outermost_query = true;
  } else {
    const auto next_step_id = ed_seq_->nextStepId(/*after_broadcast=*/true);
    CHECK(next_step_id);
    for (auto i = crt_query_step_idx_; i < static_cast<int32_t>(*next_step_id) - 1; ++i) {
      ed_seq_->next();
      ++crt_query_step_idx_;
    }
    VLOG(1) << "Next query step to execute: " << crt_query_step_idx_ + 1;
  }
  return result;
}

void PendingExecutionClosure::setStepResult(
    const int64_t subquery_id,
    const bool is_final_subquery_result,
    const std::shared_ptr<const ExecutionResult> result) {
  const auto subqueries = ra_executor_->getSubqueries();
  CHECK(ed_seq_);

  if (is_final_subquery_result) {
    CHECK_GE(subquery_id, 0);
    VLOG(1) << "Setting results for subquery " << subquery_id;
    CHECK_GE(subquery_id, 0);
    CHECK_LT(static_cast<size_t>(subquery_id), subqueries.size());
    subqueries[subquery_id]->setExecutionResult(result);
    return;
  }

  auto crt_desc = ed_seq_->getDescriptor(crt_query_step_idx_);
  CHECK(crt_desc);
  auto ra_node = crt_desc->getBody();
  CHECK(ra_node);
  ra_node->clearContextData();
  ra_node->setOutputMetainfo(result->getTargetsMeta());

  CHECK(result);
  crt_desc->setResult(*result);

  const int temp_table_id = -(static_cast<int>(ra_node->getId()));
  VLOG(1) << "Received broadcast query result, adding for temp table " << temp_table_id;
  // Remove the existing query result and replace it with the broadcasted, aggregated
  // query result
  ra_executor_->eraseFromTemporaryTables(temp_table_id);
  ra_executor_->addTemporaryTable(temp_table_id, crt_desc->getResult().getRows());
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

namespace {
// Returns a pair containing a set of tables which require a read lock, and a table of
// tables requiring a write lock. Note that the two sets may not be disjoint, as modify
// nodes typically have an underlying scan node. When taking locks, check the write lock
// set first.
class RelAlgTableNameVisitor
    : public RelAlgVisitor<std::pair<std::set<std::string>, std::set<std::string>>> {
  using TableNameModifyMap = std::pair<std::set<std::string>, std::set<std::string>>;

  TableNameModifyMap visitScan(const RelScan* scan_node) const override {
    auto td = scan_node->getTableDescriptor();
    if (td) {
      return std::make_pair(std::set<std::string>{td->tableName},
                            std::set<std::string>{});
    }
    return std::make_pair(std::set<std::string>{}, std::set<std::string>{});
    ;
  }

  TableNameModifyMap visitModify(const RelModify* modify_node) const override {
    auto td = modify_node->getTableDescriptor();
    if (td) {
      return std::make_pair(std::set<std::string>{},
                            std::set<std::string>{td->tableName});
    }
    return std::make_pair(std::set<std::string>{}, std::set<std::string>{});
  }

 private:
  TableNameModifyMap aggregateResult(const TableNameModifyMap& aggregate,
                                     const TableNameModifyMap& next_result) const final {
    auto rtn_map = aggregate;
    rtn_map.first.insert(next_result.first.begin(), next_result.first.end());
    rtn_map.second.insert(next_result.second.begin(), next_result.second.end());
    return rtn_map;
  }
  TableNameModifyMap defaultResult() const final {
    return std::make_pair(std::set<std::string>{}, std::set<std::string>{});
  }
};
}  // namespace

// Distributed mode queries can execute over multiple thirft invocations. Hold the
// distributed locks for the duration of the PendingExecutionClosure to ensure all query
// steps have completed before releasing.
PendingExecutionClosure::TableStepLocks::TableStepLocks(
    const RelAlgNode& ra_root,
    const Catalog_Namespace::Catalog& cat) {
  execute_read_lock_.reset(new mapd_shared_lock<mapd_shared_mutex>(
      *legacylockmgr::LockMgr<mapd_shared_mutex, bool>::getMutex(
          legacylockmgr::ExecutorOuterLock, true)));

  // TODO(adb): Rework the visitor logic to ensure both sets are disjoint. Perhaps we can
  // even take locking information from the aggregator.
  auto [read_lock_tables, write_lock_tables] = RelAlgTableNameVisitor().visit(&ra_root);
  std::vector<std::string> table_names;
  table_names.insert(table_names.end(), read_lock_tables.begin(), read_lock_tables.end());
  table_names.insert(
      table_names.end(), write_lock_tables.begin(), write_lock_tables.end());
  std::sort(table_names.begin(), table_names.end());

  for (const auto& table : table_names) {
    // Iterate through the combined, sorted table names. Since the read/write lock sets
    // are not disjoint, erase a table from both sets after visiting it, so tables cannot
    // be counted twice.

    if (write_lock_tables.count(table)) {
      // because we only have one executor in distributed mode, use the schema locks to
      // prevent deadlock between read + write locks when running write queries
      // (update/delete)
      table_locks_.emplace_back(
          std::make_unique<lockmgr::TableSchemaLockContainer<lockmgr::WriteLock>>(
              lockmgr::TableSchemaLockContainer<
                  lockmgr::WriteLock>::acquireTableDescriptor(cat, table)));
      table_locks_.emplace_back(
          std::make_unique<lockmgr::TableInsertLockContainer<lockmgr::WriteLock>>(
              lockmgr::TableInsertLockContainer<lockmgr::WriteLock>::acquire(
                  cat.getDatabaseId(), (*table_locks_.back())())));
    } else if (read_lock_tables.count(table)) {
      table_locks_.emplace_back(
          std::make_unique<lockmgr::TableSchemaLockContainer<lockmgr::ReadLock>>(
              lockmgr::TableSchemaLockContainer<
                  lockmgr::ReadLock>::acquireTableDescriptor(cat, table)));
      table_locks_.emplace_back(
          std::make_unique<lockmgr::TableDataLockContainer<lockmgr::ReadLock>>(
              lockmgr::TableDataLockContainer<lockmgr::ReadLock>::acquire(
                  cat.getDatabaseId(), (*table_locks_.back())())));
    }
    write_lock_tables.erase(table);
    read_lock_tables.erase(table);
  }
}

std::unordered_map<int64_t, std::unique_ptr<PendingExecutionClosure>>
    PendingExecutionClosure::pending_queries_;
int64_t PendingExecutionClosure::pending_query_next_id_{0};
std::mutex PendingExecutionClosure::pending_queries_mutex_;
