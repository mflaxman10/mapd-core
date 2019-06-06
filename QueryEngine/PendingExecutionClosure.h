/*
 * @file    PendingExecutionClosure.h
 * @author  Alex Suhan <alex@mapd.com>
 * @brief   Keeps track of current execution stage (and other state),
 *          needed for lock-step distributed query execution.
 *
 * Copyright (c) 2016 MapD Technologies, Inc.  All rights reserved.
 */
#ifndef QUERYENGINE_PENDINGEXECUTIONCLOSURE_H
#define QUERYENGINE_PENDINGEXECUTIONCLOSURE_H

#include "RelAlgExecutor.h"

#include <LockMgr/TableLockMgr.h>
#include "LockMgr/LockMgr.h"

#include <mutex>
#include <unordered_map>

struct RelAlgExecutionOptions {
  CompilationOptions co;
  ExecutionOptions eo;
  RenderInfo* render_info;
  int64_t queue_time_ms;
};

class PendingExecutionClosure {
 public:
  static void flush();
  static PendingExecutionClosure* create(const std::string& query_ra,
                                         std::unique_ptr<RelAlgExecutor> ra_executor,
                                         const Catalog_Namespace::Catalog& cat,
                                         const RelAlgExecutionOptions& rel_alg_eo);

  static FirstStepExecutionResult executeNextStep(
      const int64_t query_id,
      const AggregatedColRange& col_ranges,
      const StringDictionaryGenerations& string_dictionary_generations,
      const TableGenerations& table_generations);

  static void setCurrentSubqueryResult(
      const int64_t query_id,
      const std::shared_ptr<const ExecutionResult> result);

  static Executor* getExecutor(const int64_t query_id);

  int64_t getId() const;

  const AggregatedColRange& getColRangeCache() const;

  const StringDictionaryGenerations& getStringDictionaryGenerations() const;

  const TableGenerations& getTableGenerations() const;

 private:
  static void flushWithExternalLock();
  PendingExecutionClosure(const std::string& query_ra,
                          const int64_t id,
                          std::unique_ptr<RelAlgExecutor> ra_executor,
                          const Catalog_Namespace::Catalog& cat,
                          const RelAlgExecutionOptions& rel_alg_eo);

  FirstStepExecutionResult executeNextStep(
      const AggregatedColRange& col_ranges,
      const StringDictionaryGenerations& string_dictionary_generations,
      const TableGenerations& table_generations);

  void setCurrentSubqueryResult(const std::shared_ptr<const ExecutionResult> result);

  static PendingExecutionClosure* getClosureById(const int64_t query_id);

  const std::shared_ptr<const RelAlgNode> ra_;
  const int64_t id_;
  ssize_t crt_subquery_idx_;
  ssize_t crt_query_step_idx_;
  std::unique_ptr<RelAlgExecutor> ra_executor_;
  RelAlgExecutionOptions rel_alg_eo_;
  AggregatedColRange col_range_cache_;
  StringDictionaryGenerations string_dictionary_generations_;
  TableGenerations table_generations_;
  std::unique_ptr<ScopeGuard> leaf_execution_cleanup_;

  // Ensure closures are not destroyed during `executeNextStep`
  std::mutex current_step_mutex_;

  // TableStepLocks are high-level locks taken before the executor lock during each query
  // step. These locks mimic the locking process in MapDHandler::sql_execute_impl
  struct TableStepLocks {
    std::unique_ptr<mapd_unique_lock<mapd_shared_mutex>> checkpoint_lock_;
    std::unique_ptr<mapd_shared_lock<mapd_shared_mutex>> execute_read_lock_;

    Lock_Namespace::ReadWriteLockContainer table_lock_container;

    TableStepLocks(const std::string& query_ra, const Catalog_Namespace::Catalog& cat) {
      using namespace Lock_Namespace;

      //  UPDATE/DELETE needs to get a checkpoint lock as the first lock
      std::map<std::string, bool> table_names;
      getTableNames(table_names, query_ra);
      for (const auto& table : table_names) {
        if (table.second) {
          checkpoint_lock_.reset(new mapd_unique_lock<mapd_shared_mutex>(
              *LockMgr<mapd_shared_mutex, ChunkKey>::getMutex(LockType::CheckpointLock,
                                                              ChunkKey())));
          *checkpoint_lock_ = getTableLock<mapd_shared_mutex, mapd_unique_lock>(
              cat, table.first, LockType::CheckpointLock);
        }
      }

      // COPY_TO/SELECT: get read ExecutorOuterLock >> TableReadLock locks
      //! these locks are semi-persistent! A query thru this path seems in 2+ phases using
      // multiple Thrift requests between aggregator and leaf, so we need these locks
      // span over multi phases till query result is released in execute_first_step!
      execute_read_lock_.reset(new mapd_shared_lock<mapd_shared_mutex>(
          *LockMgr<mapd_shared_mutex, bool>::getMutex(ExecutorOuterLock, true)));
      Lock_Namespace::TableLockMgr::getTableLocks(cat,
                                                  table_names,
                                                  table_lock_container.read_locks,
                                                  table_lock_container.write_locks);
    }
  };

  const std::string query_ra_;
  const Catalog_Namespace::Catalog& cat;

  std::vector<std::shared_ptr<const ExecutionResult>> step_results_owned_;

  static std::unordered_map<int64_t, std::unique_ptr<PendingExecutionClosure>>
      pending_queries_;
  static int64_t pending_query_next_id_;
  static std::mutex pending_queries_mutex_;
};

#endif  // QUERYENGINE_PENDINGEXECUTIONCLOSURE_H
