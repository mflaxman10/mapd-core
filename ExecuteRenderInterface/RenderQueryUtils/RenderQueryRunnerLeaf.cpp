#ifdef MAPD_EDITION_EE

#include "ExecuteRenderInterface/RenderQueryUtils/RenderQueryRunnerLeaf.h"

#include "ExecuteRenderInterface/RenderQueryUtils/RenderQueryRunnerAgg.h"
#include "QueryEngine/PendingExecutionClosure.h"
#include "Shared/measure.h"

namespace QueryRenderer {

RenderQueryRunnerLeaf::RenderQueryRunnerLeaf(DBHandler& db_handler,
                                             RenderHandler::Impl& render_handler,
                                             QueryRenderManager& render_manager,
                                             const RenderSessionKey& render_session_key)
    : RenderQueryRunner(db_handler, render_handler, render_manager, render_session_key) {}

RenderQueryExecuteData RenderQueryRunnerLeaf::executeRenderQueryImpl(
    RenderQueryExecuteTimer& render_timer,
    const std::string& query_str,
    const std::string& query_ra,
    RenderHandler::Impl::QueryLockState&& query_lock_state,
    const JSONLocation* data_loc,
    const RenderQuerySpecialtyType render_query_type) {
  CHECK(executor_);
  if (RenderQueryRunnerAgg::isAggregateQuery(query_ra, render_info_.getSessionInfo())) {
    // NOTE: locks released upon leaving this scope
    auto execution_lock = std::move(query_lock_state);

    // not doing any aggregated rendering on the leaves
    // but we need to grab the resulting column types from the
    // query for proper validation
    // be sure to force render info to not be in-situ here
    render_info_.setForceNonInSituData();
    auto clock_begin = timer_start();
    auto [result, query_data_layout] = getDataLayoutFromQueryRA(query_ra);
    CHECK(render_info_.render_allocator_map_ptr);
    render_info_.render_allocator_map_ptr->setDataLayout(query_data_layout);
    render_timer.query_execution_time_ms += timer_stop(clock_begin);

    // TODO(croot): Improve the logic here to determine what's determined an agg query
    // and what's not.
    return {
        RenderQueryBufferLayouts(query_data_layout, nullptr),
        RenderQueryOutput(
            RenderQueryStructure(
                render_info_.targets,
                getReferencedTablesPostQueryRun(query_str, render_query_type)),
            RenderQueryResult(
                result.getRows(),  // using empty result rows here, and false for the
                                   // in-situ argument to force this query to be cached in
                                   // the hit-test cache. We need to do this to force the
                                   // hit-test cache table ids to be the same between here
                                   // and the aggregator. If those get out of sync, we can
                                   // have problems with hit-testing. This is needed in
                                   // particular in multi-layer rendering. For example,
                                   // currently all line-rendering is forced non-insitu,
                                   // but projection queries still run and render on the
                                   // leaves. So, if there's a multi-layer render, one
                                   // layer being a projection line render, and the other
                                   // being an aggregate query, we need the hit-test id
                                   // for the line layer to be in sync with the
                                   // aggregator. If we don't also cache the aggregate
                                   // query, the cache id can get out of sync.
                                   // TODO(croot): we need to keep this around if we ever
                                   // force queries to be non-insitu. However, if all mark
                                   // types can be run in-situ, we can set this to
                                   // nullptr, and the insitu attribute to true to bypass
                                   // the caching of this query for hit-testing.
                0,
                false,
                false))};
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
  return executeRenderQuery(render_timer,
                            query_str,
                            query_ra,
                            std::move(query_lock_state),
                            data_loc,
                            render_query_type);
}

}  // namespace QueryRenderer

#endif  // MAPD_EDITION_EE
