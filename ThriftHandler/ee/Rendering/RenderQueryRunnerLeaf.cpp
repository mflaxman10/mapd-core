#ifdef MAPD_EDITION_EE

#include "ThriftHandler/ee/Rendering/RenderQueryRunnerLeaf.h"

#include "QueryEngine/PendingExecutionClosure.h"
#include "ThriftHandler/ee/Rendering/RenderQueryRunnerAgg.h"

namespace QueryRenderer {

RenderQueryRunnerLeaf::RenderQueryRunnerLeaf(
    MapDHandler& mapd_handler,
    MapDRenderHandler& mapd_render_handler,
    QueryRenderManager& render_manager,
    const std::shared_ptr<const RenderSession> render_session)
    : RenderQueryRunner(mapd_handler,
                        mapd_render_handler,
                        render_manager,
                        std::move(render_session)) {}

RenderQueryExecuteData RenderQueryRunnerLeaf::executeRenderQueryImpl(
    RenderQueryExecuteTimer& render_timer,
    const std::string& query_str,
    const std::string& query_ra,
    const JSONLocation* data_loc,
    const RenderQuerySpecialtyType render_query_type) {
  return executeLeafRenderQuery(mapd_render_handler_,
                                query_ra,
                                *executor_,
                                render_manager_,
                                render_info_,
                                query_str,
                                data_loc,
                                render_timer,
                                render_query_type,
                                render_query_exec_opts_);
}

RenderQueryExecuteData RenderQueryRunnerLeaf::executeLeafRenderQuery(
    MapDRenderHandler& render_handler,
    const std::string& query_ra,
    Executor& executor,
    QueryRenderManager& render_manager,
    RenderInfo& render_info,
    const std::string& query_str,
    const JSONLocation* data_loc,
    RenderQueryExecuteTimer& render_timer,
    const RenderQuerySpecialtyType render_query_type,
    const RenderQueryExecutionOptions& render_query_exec_opts) {
  const auto& session_info = render_info.getSessionInfo();
  if (RenderQueryRunnerAgg::isAggregateQuery(query_ra, session_info)) {
    // not doing any aggregated rendering on the leaves
    // but we need to grab the resulting column types from the
    // query for proper validation
    const auto& cat = session_info.getCatalog();
    QueryDataLayoutShPtr query_data_layout;
    ExecutionResult result{std::make_shared<ResultSet>(std::vector<TargetInfo>{},
                                                       ExecutorDeviceType::CPU,
                                                       QueryMemoryDescriptor(),
                                                       nullptr,
                                                       nullptr),
                           {}};

    // be sure to force render info to not be in-situ here
    render_info.setForceNonInSituData();
    render_timer.query_parse_time_ms += measure<>::execution([&]() {
      std::tie(result, query_data_layout) =
          getDataLayoutFromQuery(executor, render_info, query_ra, render_query_exec_opts);
      CHECK(render_info.render_allocator_map_ptr);
      render_info.render_allocator_map_ptr->setDataLayout(query_data_layout);
    });

    // TODO(croot): Improve the logic here to determine what's determined an agg query
    // and what's not.
    return {
        {render_info.targets,
         getReferencedTablesFromRenderInfo(render_handler,
                                           cat,
                                           query_str,
                                           render_info,
                                           render_query_type,
                                           render_query_exec_opts),
         query_data_layout,
         nullptr},
        result.getRows(),  // using empty result rows here, and false for the in-situ
                           // argument to force this query to be cached in the hit-test
                           // cache. We need to do this to force the hit-test cache table
                           // ids to be the same between here and the aggregator. If those
                           // get out of sync, we can have problems with hit-testing. This
                           // is needed in particular in multi-layer rendering. For
                           // example, currently all line-rendering is forced non-insitu,
                           // but projection queries still run and render on the leaves.
                           // So, if there's a multi-layer render, one layer being a
                           // projection line render, and the other being an aggregate
                           // query, we need the hit-test id for the line layer to be in
                           // sync with the aggregator. If we don't also cache the
                           // aggregate query, the cache id can get out of sync.
                           // TODO(croot): we need to keep this around if we ever force
                           // queries to be non-insitu. However, if all mark types can be
                           // run in-situ, we can set this to nullptr, and the insitu
                           // attribute to true to bypass the caching of this query for
                           // hit-testing.
        false,
        false,
        render_info.row_set_mem_owner};
  }

  // When we get to this point we know we're on a leaf, and we know we're about to
  // execute a query, so we need to flush the leaf's pending executions to clear
  // out any previously run queries that might have failed in the aggregator but
  // haven't been flushed yet. Without doing this, if a sql query was run right before
  // this and failed with an error in the aggregator, we could hang when attempting to
  // acquire the execution lock when executing this query.
  PendingExecutionClosure::flush();

  // TODO(croot): could there ever be a case where after the above flush and before the
  // executor locks the mutex execute_mutex_ in the following execute_render_query call
  // where something slips in and grabs that lock first and doesn't clean it up? I
  // believe all those cases should be fixed with the try/except in
  // PendingExecutionClosure::executeNextStep, but not 100% sure.
  return executeRenderQuery(render_handler,
                            render_timer,
                            query_ra,
                            query_str,
                            executor,
                            data_loc,
                            render_info,
                            render_query_type,
                            render_query_exec_opts);
}

}  // namespace QueryRenderer

#endif  // MAPD_EDITION_EE
