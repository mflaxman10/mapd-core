#include "ExecuteRenderInterface/RenderQueryUtils/RenderQueryRunner.h"

#include "ExecuteRenderInterface/RenderQueryUtils/NonInsituQueryClassifier.h"
#include "ExecuteRenderInterface/RenderQueryUtils/RelScanTree.h"
#include "ExecuteRenderInterface/RenderQueryUtils/RenderRelAlgUtils.h"
#include "ExecuteRenderInterface/RenderQueryUtils/RenderResultProcessor.h"
#include "ExecuteRenderInterface/RenderQueryUtils/SQLSelectedTablesBuilder.h"
#include "LockMgr/LockMgr.h"
#include "QueryEngine/RelAlgDag.h"
#include "QueryEngine/RelAlgExecutor.h"
#include "QueryRenderer/QueryDataLayout.h"
#include "Shared/measure.h"
#include "ThriftHandler/DBHandler.h"

namespace QueryRenderer {

RenderQueryRunner::RenderQueryRunner(DBHandler& db_handler,
                                     RenderHandler::Impl& render_handler,
                                     QueryRenderManager& render_manager,
                                     const RenderSessionKey& render_session_key)
    : render_handler_(render_handler)
    , render_manager_(render_manager)
    , executor_(Executor::getExecutor(Executor::UNITARY_EXECUTOR_ID,
                                      db_handler.jit_debug_ ? "/tmp" : "",
                                      db_handler.jit_debug_ ? "mapdquery" : "",
                                      db_handler.system_parameters_))
    , render_info_(render_session_key, RenderQueryOptions())
    , render_query_exec_opts_({db_handler.allow_multifrag_,
                               db_handler.allow_loop_joins_,
                               g_enable_watchdog,
                               g_enable_dynamic_watchdog,
                               g_dynamic_watchdog_time_limit,
                               db_handler.system_parameters_.gpu_input_mem_limit,
                               db_handler.jit_debug_}) {}

void RenderQueryRunner::notifyQueryExecutionComplete() const {
  if (render_info_.render_allocator_map_ptr) {
    render_info_.render_allocator_map_ptr->prepForRendering(nullptr);
  }
}

RenderQueryParseData RenderQueryRunner::executeQueryParse(
    RenderQueryExecuteTimer& render_timer,
    const std::string& query_str,
    const JSONLocation*,
    const RenderQueryOptions& query_opts,
    const RenderQuerySpecialtyType render_query_type) {
  CHECK(render_query_type == RenderQuerySpecialtyType::POLYS)
      << "pre-parse of the render-queries are currently only supported for POLYS";

  // TODO(croot):
  // If we do a pre-parse of the query, we don't need to re-gather data, like the
  // referenced tables, during the execution of the query. We should find a way
  // that these parse-steps can be ignored during execution (and re-use the
  // RenderQueryParseData generated here during the execution)
  render_info_.reset(
      query_opts,
      true);  // true = force non-in-situ. This needs to be set for the parse/validate

  // TODO(croot): if we parse and execute, we're duplicating the parse_to_ra(...)
  // right now. This could be averted by moving query_ra outside and capture it in
  // the lambda be we need to be careful about the mult-layer case, so the
  // query_ra needs to be cleared out after every execution to clear it out before
  // the parse/execution of the next layer's query
  RenderHandler::Impl::QueryLockState query_lock_state;
  auto clock_begin = timer_start();
  auto query_ra = render_handler_.parseToRelAlgAndAcquireLocks(
      query_str, render_info_, &query_lock_state);
  render_timer.query_parse_time_ms += timer_stop(clock_begin);

  clock_begin = timer_start();
  auto query_data_layout = getDataLayoutFromQueryRA(query_ra).second;
  render_timer.query_execution_time_ms += timer_stop(clock_begin);

  // TODO(croot): note that the following is passing the query_data_layout as the
  // ssbo layout when a lines/polys render. Could there ever be a situation where
  // the data from the query for lines/polys could go in the vbo? If so, we need
  // to properly populate the vbo here then too.
  const bool is_notpolyline_render = render_query_type == RenderQuerySpecialtyType::NONE;
  return {
      RenderQueryStructure(render_info_.targets,
                           getReferencedTablesPostQueryRun(query_str, render_query_type)),
      RenderQueryBufferLayouts((is_notpolyline_render ? query_data_layout : nullptr),
                               (is_notpolyline_render ? nullptr : query_data_layout))};
}

RenderQueryExecuteData RenderQueryRunner::executeQuery(
    RenderQueryExecuteTimer& render_timer,
    const std::string& query_str,
    const JSONLocation* data_loc,
    const RenderQueryOptions& query_opts,
    const RenderQuerySpecialtyType render_query_type,
    bool force_non_in_situ_render) {
  // reset any layouts from prior executions
  render_info_.reset(query_opts, force_non_in_situ_render);

#ifndef HAVE_CUDA
  // no CUDA at all
  render_info_.disableCudaBuffers();
#endif

  // TODO(croot): if we parse and execute, we're duplicating the
  // parse_to_ra(...) right now. This could be averted by moving query_ra
  // outside and capture it in the lambda be we need to be careful about the
  // mult-layer case, so the query_ra needs to be cleared out after every
  // execution to clear it out before the parse/execution of the next layer's
  // query
  RenderHandler::Impl::QueryLockState query_lock_state;
  auto clock_begin = timer_start();
  auto query_ra = render_handler_.parseToRelAlgAndAcquireLocks(
      query_str, render_info_, &query_lock_state);
  render_timer.query_parse_time_ms += timer_stop(clock_begin);

  // NOTE: render allocator only really needs to be initialized for in-situ queries, but
  // we won't know that until after the query is executed. Any hit initializing the
  // allocator for all queries should be negligible.
  // TODO(croot): could look into lazy initialization.
  initRenderAllocator();

  auto render_query_execute_data = executeRenderQueryImpl(render_timer,
                                                          query_str,
                                                          query_ra,
                                                          std::move(query_lock_state),
                                                          data_loc,
                                                          render_query_type);

  if (query_opts.requiresPhysicalTables() &&
      render_query_execute_data.getSqlSelectedPhysicalTables().empty()) {
    throw std::runtime_error(
        "Cannot complete render_vega request because physical tables are required, but "
        "there are no physical tables found in the query \"" +
        query_str + "\"." +
        (query_opts.isHitTestingEnabled()
             ? " Physical tables are required because hit-testing is enabled."
             : ""));
  }

  return render_query_execute_data;
}

std::vector<int32_t> RenderQueryRunner::getStringIds(
    const std::string& col_name,
    const std::vector<std::string>& col_vals,
    const QueryDataLayout* query_data_layout,
    const ResultSet* results,
    const bool warn) const {
  return RenderResultProcessor::getStringIds(
      *executor_, col_name, col_vals, query_data_layout, results, warn);
}

std::vector<std::string> RenderQueryRunner::getStringsFromIds(
    const std::string& col_name,
    const std::vector<int32_t>& ids,
    const QueryDataLayout* query_data_layout,
    const ResultSet* results) const {
  return RenderResultProcessor::getStringsFromIds(
      *executor_, col_name, ids, query_data_layout, results);
}

ExecutionResult RenderQueryRunner::validateQuery(
    Executor& executor,
    RenderInfo& render_info,
    const std::string& query_ra,
    const RenderQueryExecutionOptions& render_query_exec_opts) {
  const auto& session_info = render_info.getSessionInfo();
  const auto [compilation_opts, execution_opts] =
      render_query_exec_opts.convertToRelAlgExecutorOptions(session_info, true);
  auto rel_alg_dag =
      RelAlgDagBuilder::buildDag(query_ra, session_info.getCatalog(), false);
  auto rel_scan_tree = RelScanTree::create(*rel_alg_dag);
  NonInsituQueryClassifier::classify(render_info, rel_scan_tree.get());
  RenderRelAlgUtils::alterRAForRender(rel_scan_tree.get(), render_info);
  RelAlgDagBuilder::optimizeDag(*rel_alg_dag);
  return RelAlgExecutor(&executor, session_info.getCatalog(), std::move(rel_alg_dag))
      .executeRelAlgQuery(compilation_opts, execution_opts, false, &render_info);
}

ExecutionResult RenderQueryRunner::executeQuery(
    Executor& executor,
    RenderInfo& render_info,
    LeafAggregator* leaf_aggregator,
    const std::string& query_ra,
    const RenderQueryExecutionOptions& render_query_exec_opts) {
  const auto& session_info = render_info.getSessionInfo();
  const auto [compilation_opts, execution_opts] =
      render_query_exec_opts.convertToRelAlgExecutorOptions(session_info, false);
  if (compilation_opts.device_type == ExecutorDeviceType::CPU &&
      render_info.useCudaBuffers()) {
    render_info.setForceNonInSituData();
  }

  // TODO(croot): verify that there are no MODIFY nodes in the tree?
  // A couple ways we could do this:
  //  1) check the query ra for MODIFY nodes
  //  2) check the std::map of table names from DBHandler::parse_to_ra() that is
  //     formatted for locking. If that map has a 'true' attached to any table name, that
  //     means an inserted, updated, or deleted is attempted.

  if (leaf_aggregator) {
    const auto agg_result = leaf_aggregator->execute(
        &executor, session_info, query_ra, "", "", execution_opts, false, &render_info);
    return {std::move(agg_result.rs), std::move(agg_result.targets_meta)};
  }
  auto rel_alg_dag =
      RelAlgDagBuilder::buildDag(query_ra, session_info.getCatalog(), false);

  // build an alternate bi-directional tree representation of the dag for easier
  // dag traversal isolated to paths with a direct line-of-sight to RelScan nodes without
  // going through aggregates
  auto rel_scan_tree = RelScanTree::create(*rel_alg_dag);

  // we need to do a scan of the ra tree to determine if we need to set or force the query
  // non-insitu. Queries should only be forced non-insitu for the purposes of
  // hit-testing (rebuilding the query for hit-testing would not work or would otherwise
  // be slow). There are a handful of cases where queries should run non-insitu regardless
  // of whether hit-testing is enabled or not (i.e. aggregate queries or queries w/ window
  // functions or cursor-less table functions)
  NonInsituQueryClassifier::classify(render_info, rel_scan_tree.get());

  // Alter the RA for render. Do this before any flattening/optimizations are done to
  // the tree.
  RenderRelAlgUtils::alterRAForRender(rel_scan_tree.get(), render_info);

  RelAlgDagBuilder::optimizeDag(*rel_alg_dag);

  return RelAlgExecutor(&executor, session_info.getCatalog(), std::move(rel_alg_dag))
      .executeRelAlgQuery(compilation_opts, execution_opts, false, &render_info);
}

RenderQueryExecuteData RenderQueryRunner::executeRenderQueryImpl(
    RenderQueryExecuteTimer& render_timer,
    const std::string& query_str,
    const std::string& query_ra,
    RenderHandler::Impl::QueryLockState&& query_lock_state,
    const JSONLocation* data_loc,
    const RenderQuerySpecialtyType render_query_type) {
  // now run the query
  auto rtnData = executeRenderQuery(render_timer,
                                    query_str,
                                    query_ra,
                                    std::move(query_lock_state),
                                    data_loc,
                                    render_query_type);

  return rtnData;
}

void RenderQueryRunner::initRenderAllocator() {
  if (!render_info_.render_allocator_map_ptr) {
    render_info_.render_allocator_map_ptr =
        std::make_unique<RenderAllocatorMap>(&render_manager_);
  }
}

SQLSelectedTableContainer RenderQueryRunner::getReferencedTablesPostQueryRun(
    const std::string& query_str,
    const RenderQuerySpecialtyType render_query_type) {
  // maintains the list of tables/views used in the query
  SQLSelectedTableContainer sql_selected_tables;

  // builds the list of tables/views and resolves views
  SQLSelectedTablesBuilder table_builder{*this, sql_selected_tables};

  const auto& cat = render_info_.render_session_key.getSessionInfo().getCatalog();
  for (const auto& table_name : render_info_.table_names) {
    const auto tablemeta = cat.getMetadataForTable(table_name);
    CHECK(tablemeta) << "Cant get metadata for table \"" << table_name << "\"";
    table_builder.push_back(cat, *tablemeta);
  }

  return sql_selected_tables;
}

std::pair<ExecutionResult, QueryDataLayoutShPtr>
RenderQueryRunner::getDataLayoutFromQueryRA(const std::string& query_ra) {
  CHECK(executor_);
  auto result =
      validateQuery(*executor_, render_info_, query_ra, render_query_exec_opts_);
  return std::make_pair(
      result,
      std::make_shared<QueryDataLayout>(&render_info_.getSessionInfo().getCatalog(),
                                        render_info_.targets,
                                        QueryDataLayout::LayoutType::INTERLEAVED,
                                        QueryDataLayout::query_sql_type_to_render_type));
}

RenderQueryExecuteData RenderQueryRunner::executeRenderQuery(
    RenderQueryExecuteTimer& render_timer,
    const std::string& query_str,
    const std::string& query_ra,
    RenderHandler::Impl::QueryLockState&& query_lock_state,
    const JSONLocation* data_loc,
    const RenderQuerySpecialtyType render_query_type) {
  CHECK(executor_);
  const auto& session_info = render_info_.getSessionInfo();

  // TODO(croot): have a utility function to execute queries, probably in DBHandler
  // somewhere so that we don't have two execution paths. Right now there are 2, the
  // execution path for sql_execute, and the execution path for render_vega when there
  // are sql queries. A single place would be preferred so that there is only one place
  // to add new code and to keep the two paths in sync when executing queries (the flush
  // in execute_leaf_render_query would've been caught immediately had that been done)
  //
  // The two code paths were split because DBHandler::sql_query_impl was designed to
  // work in the Thrift object space, where here we're not. So a proper utility function
  // would act as another layer of abstraction that DBHandler::sql_query_impl would
  // call.

  bool could_run_in_situ{false};
  ExecutionResult exe_result;
  SQLSelectedTableContainer sql_selected_tables;
  std::chrono::steady_clock::time_point result_processor_clock;
  {
    // NOTE: locks will be released upon exit of this block
    auto execute_locks = std::move(query_lock_state);

    auto execution_clock = timer_start();
    exe_result = executeQuery(
        *executor_, render_info_, nullptr, query_ra, render_query_exec_opts_);

    // couldRunInSitu needs to be called directly after executeRelAlgQuery & before the
    // render...() calls below since the render() call can monkey with the render_info
    // state
    // TODO(croot): revisit this function so that it isn't stateful Perhaps a
    // finish_execution() method could be called at the conclusion of the
    // executeRelAlgQuery above that would handle copying state on whether the query
    // "could" be run in-situ
    could_run_in_situ = render_info_.couldRunInSitu();
    const auto& results = exe_result.getRows();

    // reduce execution time by the time spent during queue waiting
    render_timer.query_execution_time_ms +=
        timer_stop(execution_clock) - results->getQueueTime();
    render_timer.queue_time_ms += results->getQueueTime();

    // start clock for query result processing
    result_processor_clock = timer_start();

    // need to call getReferencedTablesPostQueryRun under execution locks to keep the
    // catalog in-sync with what was used in query execution
    sql_selected_tables = getReferencedTablesPostQueryRun(query_str, render_query_type);
  }

  uint64_t num_rows{0};
  if (render_info_.isPotentialInSituRender()) {
    // in-situ data
    render_info_.setInSituDataIfUnset(true);
    switch (render_query_type) {
      case RenderQuerySpecialtyType::POLYS: {
        num_rows = RenderResultProcessor::renderGeoInSitu(
            *executor_,
            render_manager_,
            RenderResultProcessor::InSituGeoRenderType::kPOLYGONS,
            query_str,
            exe_result,
            session_info,
            data_loc,
            render_info_);
        break;
      }
      case RenderQuerySpecialtyType::LINES: {
        num_rows = RenderResultProcessor::renderGeoInSitu(
            *executor_,
            render_manager_,
            RenderResultProcessor::InSituGeoRenderType::kLINES,
            query_str,
            exe_result,
            session_info,
            data_loc,
            render_info_);
        break;
      }
      case RenderQuerySpecialtyType::NONE: {
        num_rows = RenderResultProcessor::renderPointsInSitu(*executor_, render_info_);
        break;
      }
      default: {
        CHECK(false);
        break;
      }
    }
  } else if (!render_info_.hasInSituData()) {
    // non-in-situ data
    switch (render_query_type) {
      case RenderQuerySpecialtyType::POLYS: {
        num_rows = RenderResultProcessor::renderPolygonsNonInSitu(*executor_,
                                                                  render_manager_,
                                                                  query_str,
                                                                  exe_result,
                                                                  session_info,
                                                                  data_loc,
                                                                  render_info_);
        break;
      }
      case RenderQuerySpecialtyType::LINES: {
        num_rows = RenderResultProcessor::renderLinesNonInSitu(*executor_,
                                                               render_manager_,
                                                               query_str,
                                                               exe_result,
                                                               session_info,
                                                               data_loc,
                                                               render_info_);
        break;
      }
      case RenderQuerySpecialtyType::NONE: {
        num_rows = RenderResultProcessor::renderPointsNonInSitu(
            *executor_, query_str, exe_result, session_info, data_loc, render_info_);
        break;
      }
      default: {
        CHECK(false);
        break;
      }
    }
  } else {
    throw std::runtime_error("Invalid in-situ-state/render-query-type combination!");
  }

  render_timer.render_time_ms += timer_stop(result_processor_clock);

  return {RenderQueryBufferLayouts(render_info_.getQueryVboLayout(),
                                   render_info_.getQuerySsboLayout()),
          RenderQueryOutput(
              RenderQueryStructure(render_info_.targets, std::move(sql_selected_tables)),
              RenderQueryResult(exe_result.getRows(),
                                num_rows,
                                render_info_.hasInSituData(),
                                could_run_in_situ))};
}

}  // namespace QueryRenderer
