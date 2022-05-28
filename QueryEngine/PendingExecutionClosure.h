/*
 * Copyright 2022 HEAVY.AI, Inc.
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

/**
 * @file    PendingExecutionClosure.h
 * @brief   Keeps track of current execution stage (and other state),
 *          needed for lock-step distributed query execution.
 *
 */
#ifndef QUERYENGINE_PENDINGEXECUTIONCLOSURE_H
#define QUERYENGINE_PENDINGEXECUTIONCLOSURE_H

#include <mutex>
#include <unordered_map>

#include "LockMgr/LockMgr.h"
#include "QueryEngine/RelAlgExecutor.h"

struct RelAlgExecutionOptions {
  CompilationOptions co;
  ExecutionOptions eo;
  RenderInfo* render_info;
  int64_t queue_time_ms;
};

class PendingExecutionClosure {
 public:
  static void flush();
  static PendingExecutionClosure* create(std::unique_ptr<RelAlgExecutor> ra_executor,
                                         Catalog_Namespace::Catalog& cat,
                                         const RelAlgExecutionOptions& rel_alg_eo);

  static QueryStepExecutionResult executeQueryStep(
      const int64_t query_id,
      const int64_t subquery_id,
      const AggregatedColRange& col_ranges,
      const StringDictionaryGenerations& string_dictionary_generations,
      const TableGenerations& table_generations);

  static void setStepResultForQuery(const int64_t query_id,
                                    const int64_t subquery_id,
                                    const bool is_final_subquery_result,
                                    const std::shared_ptr<const ExecutionResult> result);

  static Executor* getExecutor(const int64_t query_id);

  int64_t getId() const;

  const AggregatedColRange& getColRangeCache() const;

  const StringDictionaryGenerations& getStringDictionaryGenerations() const;

  const TableGenerations& getTableGenerations() const;

 private:
  static void flushWithExternalLock();
  PendingExecutionClosure(const int64_t id,
                          std::unique_ptr<RelAlgExecutor> ra_executor,
                          Catalog_Namespace::Catalog& cat,
                          const RelAlgExecutionOptions& rel_alg_eo);

  QueryStepExecutionResult executeNextStep(
      const int64_t subquery_id,
      const AggregatedColRange& col_ranges,
      const StringDictionaryGenerations& string_dictionary_generations,
      const TableGenerations& table_generations);

  void setStepResult(const int64_t subquery_id,
                     const bool is_final_subquery_result,
                     const std::shared_ptr<const ExecutionResult> result);

  static PendingExecutionClosure* getClosureById(const int64_t query_id);

  const int64_t id_;
  int64_t crt_subquery_idx_;
  int64_t crt_query_step_idx_;
  std::unique_ptr<RelAlgExecutor> ra_executor_;
  RelAlgExecutionOptions rel_alg_eo_;
  AggregatedColRange col_range_cache_;
  StringDictionaryGenerations string_dictionary_generations_;
  TableGenerations table_generations_;
  std::unique_ptr<ScopeGuard> leaf_execution_cleanup_;

  // Ensure closures are not destroyed during `executeNextStep`
  std::mutex current_step_mutex_;

  // TableStepLocks are high-level locks taken before the executor lock during each query
  // step. These locks mimic the locking process in DBHandler::sql_execute_impl
  struct TableStepLocks {
    std::unique_ptr<
        heavyai::shared_lock<legacylockmgr::WrapperType<heavyai::shared_mutex>>>
        execute_read_lock_;
    lockmgr::LockedTableDescriptors table_locks_;

    TableStepLocks(const RelAlgNode& ra_root, Catalog_Namespace::Catalog& cat);
  };

  Catalog_Namespace::Catalog& cat;

  std::unique_ptr<RaExecutionSequence> ed_seq_;
  static std::unordered_map<int64_t, std::unique_ptr<PendingExecutionClosure>>
      pending_queries_;
  static int64_t pending_query_next_id_;
  static std::mutex pending_queries_mutex_;
};

#endif  // QUERYENGINE_PENDINGEXECUTIONCLOSURE_H
