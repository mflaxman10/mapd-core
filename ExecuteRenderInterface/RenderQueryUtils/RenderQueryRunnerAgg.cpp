#ifdef MAPD_EDITION_EE

#include "ExecuteRenderInterface/RenderQueryUtils/RenderQueryRunnerAgg.h"

#include <rapidjson/document.h>

#include "ExecuteRenderInterface/RenderQueryUtils/RenderResultProcessor.h"
#include "ThriftHandler/DBHandler.h"

namespace QueryRenderer {

RenderQueryRunnerAgg::RenderQueryRunnerAgg(DBHandler& db_handler,
                                           RenderHandler::Impl& render_handler,
                                           QueryRenderManager& render_manager,
                                           const RenderSessionKey& render_session_key)
    : RenderQueryRunner(db_handler, render_handler, render_manager, render_session_key)
    , leaf_aggregator_(db_handler.leaf_aggregator_) {}

RenderQueryExecuteData RenderQueryRunnerAgg::executeRenderQueryImpl(
    RenderQueryExecuteTimer& render_timer,
    const std::string& query_ra,
    std::unique_ptr<RelAlgDag> rel_alg_dag,
    RenderHandler::Impl::QueryLockState&& query_lock_state,
    const JSONLocation* data_loc,
    const RenderQuerySpecialtyType render_query_type) {
  if (render_info_.isInSitu()) {
    // Locks needs to be acquired thru the getReferencedTablesPostQueryRun() method. Locks
    // will be released upon exist of this scope.
    auto execution_lock = std::move(query_lock_state);

    auto clock_begin = timer_start();
    auto [result, query_data_layout] = getDataLayoutFromRelAlgDag(std::move(rel_alg_dag));
    render_info_.render_allocator_map_ptr->setDataLayout(query_data_layout);
    render_timer.query_execution_time_ms += timer_stop(clock_begin);

    return {RenderQueryBufferLayouts(query_data_layout, nullptr),
            RenderQueryOutput(
                RenderQueryStructure(render_info_.targets,
                                     getReferencedTablesPostQueryRun(render_query_type),
                                     render_info_.getInSituFlags()),
                RenderQueryResult(result.getRows(), 0, heavyai::InSituFlags::kInSitu))};
  } else {
    render_info_.setNonInSitu();

    // NOTE: table/query execution lock ownership passed down.
    return executeAggRenderQuery(
        render_timer, query_ra, std::move(query_lock_state), data_loc, render_query_type);
  }
}

RenderQueryExecuteData RenderQueryRunnerAgg::executeAggRenderQuery(
    RenderQueryExecuteTimer& render_timer,
    const std::string& query_ra,
    RenderHandler::Impl::QueryLockState&& query_lock_state,
    const JSONLocation* data_loc,
    const RenderQuerySpecialtyType render_query_type) {
  const auto& session_info = render_info_.getSessionInfo();

  ExecutionResult exe_result;
  SQLSelectedTableContainer sql_selected_tables;
  std::chrono::steady_clock::time_point result_processor_clock;
  {
    // NOTE: locks get released upon leaving this scope
    auto execution_lock = std::move(query_lock_state);

    const auto execution_clock = timer_start();

    const auto [compilation_opts, execution_opts] =
        render_query_exec_opts_.convertToRelAlgExecutorOptions(session_info, false);

    CHECK(render_info_.isNonInSitu());

    auto const& db_handler = getDBHandler();
    auto executor = Executor::getExecutor(Executor::UNITARY_EXECUTOR_ID,
                                          db_handler.jit_debug_ ? "/tmp" : "",
                                          db_handler.jit_debug_ ? "mapdquery" : "",
                                          db_handler.system_parameters_);

    const auto agg_result = leaf_aggregator_.execute(executor.get(),
                                                     session_info,
                                                     query_ra,
                                                     "",
                                                     "",
                                                     execution_opts,
                                                     false,
                                                     &render_info_);
    exe_result = {std::move(agg_result.rs), std::move(agg_result.targets_meta)};

    const auto& results = exe_result.getRows();

    // reduce execution time by the time spent during queue waiting
    render_timer.query_execution_time_ms +=
        timer_stop(execution_clock) - results->getQueueTime();
    render_timer.queue_time_ms += results->getQueueTime();

    // start clock for query result processing
    result_processor_clock = timer_start();

    // this call needs to be kept under the execution lock to keep the catalog in sync
    // with the executor
    sql_selected_tables = getReferencedTablesPostQueryRun(render_query_type);
  }

  uint64_t num_rows{0};
  CHECK(!render_info_.isInSitu());
  switch (render_query_type) {
    case RenderQuerySpecialtyType::kPolys: {
      num_rows = RenderResultProcessor::renderPolygonsNonInSitu(
          render_manager_, exe_result, session_info, data_loc, render_info_);
      break;
    }
    case RenderQuerySpecialtyType::kLines:
      num_rows = RenderResultProcessor::renderLinesNonInSitu(
          render_manager_, exe_result, session_info, data_loc, render_info_);
      break;
    case RenderQuerySpecialtyType::kNone:
      num_rows = RenderResultProcessor::renderPointsNonInSitu(
          render_manager_, exe_result, session_info, data_loc, render_info_);
      break;
    case RenderQuerySpecialtyType::kMesh2d:
      THROW_RUNTIME_EX("Mesh2d rendering is not supported in distributed.");
      break;
  }

  render_timer.render_time_ms += timer_stop(result_processor_clock);

  return {RenderQueryBufferLayouts(render_info_.getQueryVboLayout(),
                                   render_info_.getQuerySsboLayout()),
          RenderQueryOutput(
              RenderQueryStructure(render_info_.targets,
                                   std::move(sql_selected_tables),
                                   render_info_.getInSituFlags()),
              RenderQueryResult(
                  exe_result.getRows(), num_rows, render_info_.getInSituFlags()))};
}

}  // namespace QueryRenderer

#endif  // MAPD_EDITION_EE
