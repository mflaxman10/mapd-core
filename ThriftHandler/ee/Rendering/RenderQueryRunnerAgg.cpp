#ifdef MAPD_EDITION_EE

#include "ThriftHandler/ee/Rendering/RenderQueryRunnerAgg.h"

namespace QueryRenderer {

RenderQueryRunnerAgg::RenderQueryRunnerAgg(
    MapDHandler& mapd_handler,
    MapDRenderHandler& mapd_render_handler,
    QueryRenderManager& render_manager,
    const std::shared_ptr<const RenderSession> render_session)
    : RenderQueryRunner(mapd_handler,
                        mapd_render_handler,
                        render_manager,
                        std::move(render_session))
    , leaf_aggregator_(mapd_handler.leaf_aggregator_) {}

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
    const JSONLocation* data_loc,
    const RenderQuerySpecialtyType render_query_type) {
  const auto& session_info = render_info_.getSessionInfo();
  const auto& cat = session_info.getCatalog();
  if (!isAggregateQuery(query_ra, render_info_.getSessionInfo())) {
    QueryDataLayoutShPtr query_data_layout;
    ExecutionResult result{std::make_shared<ResultSet>(std::vector<TargetInfo>{},
                                                       ExecutorDeviceType::CPU,
                                                       QueryMemoryDescriptor(),
                                                       nullptr,
                                                       nullptr),
                           {}};

    // be sure to force non-in-situ data in this case
    render_info_.setForceNonInSituData();
    auto execution_time = measure<>::execution([&]() {
      std::tie(result, query_data_layout) = getDataLayoutFromQuery(
          *executor_, render_info_, query_ra, render_query_exec_opts_);

      render_info_.render_allocator_map_ptr->setDataLayout(query_data_layout);
    });
    render_timer.query_execution_time_ms += execution_time;

    if (render_query_type == RenderQuerySpecialtyType::LINES) {
      // For lines, we force all queries to be non-in-situ, but in
      // distributed, we still render non-agg queries directly on the leaves.
      // So, in order for hit-testing to work appropriately, we need to tell
      // the caller that there were results, and that it didn't run in-situ
      // but it could run in-situ. This will store the empty results in the
      // query cache for hit-testing which can then be appropriately handled
      // in get_result_row_for_pixel.
      return {{render_info_.targets,
               getReferencedTablesFromRenderInfo(mapd_render_handler_,
                                                 cat,
                                                 query_str,
                                                 render_info_,
                                                 render_query_type,
                                                 render_query_exec_opts_),
               query_data_layout,
               nullptr},
              result.getRows(),
              false,  // set in-situ flag to false
              true,
              render_info_.row_set_mem_owner};
    }

    // TODO(croot): Improve the logic here to determine what's determined an
    // agg query and what's not.
    return {{render_info_.targets,
             getReferencedTablesFromRenderInfo(mapd_render_handler_,
                                               cat,
                                               query_str,
                                               render_info_,
                                               render_query_type,
                                               render_query_exec_opts_),
             query_data_layout,
             nullptr},
            result.getRows(),
            true,
            true,
            render_info_.row_set_mem_owner};
  }

  render_info_.setInSituDataIfUnset(false);
  auto rtnData = executeAggRenderQuery(leaf_aggregator_,
                                       mapd_render_handler_,
                                       render_timer,
                                       query_ra,
                                       query_str,
                                       *executor_,
                                       data_loc,
                                       render_info_,
                                       render_query_type,
                                       render_query_exec_opts_);

  CHECK_GT(rtnData.referenced_tables.phys_tables.size(), 0u);
  return rtnData;
}

RenderQueryExecuteData RenderQueryRunnerAgg::executeAggRenderQuery(
    LeafAggregator& leaf_aggregator,
    MapDRenderHandler& render_handler,
    RenderQueryExecuteTimer& render_timer,
    const std::string& query_ra,
    const std::string& query_str,
    Executor& executor,
    const JSONLocation* data_loc,
    RenderInfo& render_info,
    const RenderQuerySpecialtyType render_query_type,
    const RenderQueryExecutionOptions& render_query_exec_opts) {
  const auto& session_info = render_info.getSessionInfo();
  const auto& cat = session_info.getCatalog();

  const auto clock_begin = timer_start();
  const auto exe_result = executeQuery(
      executor, render_info, &leaf_aggregator, query_ra, render_query_exec_opts);
  auto execute_time_ms = timer_stop(clock_begin);

  const auto& results = exe_result.getRows();

  // reduce execution time by the time spent during queue waiting
  execute_time_ms -= results->getQueueTime();
  render_timer.queue_time_ms += results->getQueueTime();

  CHECK(!render_info.hasInSituData());
  std::shared_ptr<ResultSet> rendered_results;
  switch (render_query_type) {
    case RenderQuerySpecialtyType::POLYS: {
      auto referenced_tables = getReferencedTablesFromRenderInfo(render_handler,
                                                                 cat,
                                                                 query_str,
                                                                 render_info,
                                                                 render_query_type,
                                                                 render_query_exec_opts);
      rendered_results =
          executor.renderPolygonsNonInSitu(query_str,
                                           exe_result,
                                           session_info,
                                           1,
                                           data_loc,
                                           &render_info,
                                           referenced_tables.phys_tables[0].table_name);
      break;
    }
    case RenderQuerySpecialtyType::LINES:
      rendered_results = executor.renderLinesNonInSitu(
          query_str, exe_result, session_info, 1, data_loc, &render_info);
      break;
    case RenderQuerySpecialtyType::NONE:
      rendered_results = executor.renderPointsNonInSitu(
          query_str, exe_result, session_info, 1, data_loc, &render_info);
      break;
    default: {
      CHECK(false);
      break;
    }
  }
  render_timer.render_time_ms += rendered_results->getRenderTime();
  render_timer.queue_time_ms += rendered_results->getQueueTime();

  render_timer.query_execution_time_ms += execute_time_ms;

  return {{render_info.targets,
           getReferencedTablesFromRenderInfo(render_handler,
                                             cat,
                                             query_str,
                                             render_info,
                                             render_query_type,
                                             render_query_exec_opts),
           render_info.getQueryVboLayout(),
           render_info.getQuerySsboLayout()},
          results,
          render_info.hasInSituData(),
          false,  // distributed agg queries can never run in-situ
          render_info.row_set_mem_owner};
}

}  // namespace QueryRenderer

#endif  // MAPD_EDITION_EE
