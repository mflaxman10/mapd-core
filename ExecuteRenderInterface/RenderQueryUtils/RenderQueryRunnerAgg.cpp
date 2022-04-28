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

bool RenderQueryRunnerAgg::isAggregateQuery(
    const std::string& query_ra,
    const Catalog_Namespace::SessionInfo& session_info) {
  rapidjson::Document query_ast;
  query_ast.Parse(query_ra.c_str());
  CHECK(!query_ast.HasParseError());
  CHECK(query_ast.IsObject());
  const auto& rels = field(query_ast, "rels");
  CHECK(rels.IsArray());
  for (auto rels_it = rels.Begin(); rels_it != rels.End(); ++rels_it) {
    const auto& crt_node = *rels_it;
    const auto rel_op = json_str(field(crt_node, "relOp"));
    if (rel_op == std::string("LogicalAggregate")) {
      return true;
    }
  }
  return false;
}

RenderQueryExecuteData RenderQueryRunnerAgg::executeRenderQueryImpl(
    RenderQueryExecuteTimer& render_timer,
    const std::string& query_str,
    const std::string& query_ra,
    RenderHandler::Impl::QueryLockState&& query_lock_state,
    const JSONLocation* data_loc,
    const RenderQuerySpecialtyType render_query_type) {
  if (!isAggregateQuery(query_ra, render_info_.getSessionInfo())) {
    // Locks needs to be acquired thru the getReferencedTablesPostQueryRun() method. Locks
    // will be released upon exist of this scope.
    auto execution_lock = std::move(query_lock_state);

    // be sure to force non-in-situ data in this case
    render_info_.setForceNonInSituData();
    auto clock_begin = timer_start();
    auto [result, query_data_layout] = getDataLayoutFromQueryRA(query_ra);
    render_info_.render_allocator_map_ptr->setDataLayout(query_data_layout);
    render_timer.query_execution_time_ms += timer_stop(clock_begin);

    if (render_query_type == RenderQuerySpecialtyType::LINES) {
      // For lines, we force all queries to be non-in-situ, but in
      // distributed, we still render non-agg queries directly on the leaves.
      // So, in order for hit-testing to work appropriately, we need to tell
      // the caller that there were results, and that it didn't run in-situ
      // but it could run in-situ. This will store the empty results in the
      // query cache for hit-testing which can then be appropriately handled
      // in get_result_row_for_pixel.
      return {RenderQueryBufferLayouts(query_data_layout, nullptr),
              RenderQueryOutput(RenderQueryStructure(render_info_.targets,
                                                     getReferencedTablesPostQueryRun(
                                                         query_str, render_query_type)),
                                RenderQueryResult(result.getRows(),
                                                  0,
                                                  false,  // set in-situ flag to false
                                                  true))};
    }

    // TODO(croot): Improve the logic here to determine what's determined an
    // agg query and what's not.
    return {RenderQueryBufferLayouts(query_data_layout, nullptr),
            RenderQueryOutput(RenderQueryStructure(render_info_.targets,
                                                   getReferencedTablesPostQueryRun(
                                                       query_str, render_query_type)),
                              RenderQueryResult(result.getRows(), 0, true, true))};
  }

  render_info_.setInSituDataIfUnset(false);

  // NOTE: table/query execution lock ownership passed down.
  return executeAggRenderQuery(render_timer,
                               query_str,
                               query_ra,
                               std::move(query_lock_state),
                               data_loc,
                               render_query_type);
}

RenderQueryExecuteData RenderQueryRunnerAgg::executeAggRenderQuery(
    RenderQueryExecuteTimer& render_timer,
    const std::string& query_str,
    const std::string& query_ra,
    RenderHandler::Impl::QueryLockState&& query_lock_state,
    const JSONLocation* data_loc,
    const RenderQuerySpecialtyType render_query_type) {
  CHECK(executor_);
  const auto& session_info = render_info_.getSessionInfo();

  ExecutionResult exe_result;
  SQLSelectedTableContainer sql_selected_tables;
  std::chrono::steady_clock::time_point result_processor_clock;
  {
    // NOTE: locks get released upon leaving this scope
    auto execution_lock = std::move(query_lock_state);

    const auto execution_clock = timer_start();
    exe_result = executeQuery(
        *executor_, render_info_, &leaf_aggregator_, query_ra, render_query_exec_opts_);

    const auto& results = exe_result.getRows();

    // reduce execution time by the time spent during queue waiting
    render_timer.query_execution_time_ms +=
        timer_stop(execution_clock) - results->getQueueTime();
    render_timer.queue_time_ms += results->getQueueTime();

    // start clock for query result processing
    result_processor_clock = timer_start();

    // this call needs to be kept under the execution lock to keep the catalog in sync
    // with the executor
    sql_selected_tables = getReferencedTablesPostQueryRun(query_str, render_query_type);
  }

  uint64_t num_rows{0};
  CHECK(!render_info_.hasInSituData());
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
    case RenderQuerySpecialtyType::LINES:
      num_rows = RenderResultProcessor::renderLinesNonInSitu(*executor_,
                                                             render_manager_,
                                                             query_str,
                                                             exe_result,
                                                             session_info,
                                                             data_loc,
                                                             render_info_);
      break;
    case RenderQuerySpecialtyType::NONE:
      num_rows = RenderResultProcessor::renderPointsNonInSitu(
          *executor_, query_str, exe_result, session_info, data_loc, render_info_);
      break;
    default: {
      CHECK(false);
      break;
    }
  }

  render_timer.render_time_ms += timer_stop(result_processor_clock);

  return {
      RenderQueryBufferLayouts(render_info_.getQueryVboLayout(),
                               render_info_.getQuerySsboLayout()),
      RenderQueryOutput(
          RenderQueryStructure(render_info_.targets, std::move(sql_selected_tables)),
          RenderQueryResult(exe_result.getRows(),
                            num_rows,
                            render_info_.hasInSituData(),
                            false))  // distributed agg queries can never run in-situ
  };
}

}  // namespace QueryRenderer

#endif  // MAPD_EDITION_EE
