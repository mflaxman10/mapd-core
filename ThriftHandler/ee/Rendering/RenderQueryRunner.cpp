#include "ThriftHandler/ee/Rendering/RenderQueryRunner.h"

#include "QueryEngine/RelAlgExecutor.h"
#include "QueryRenderer/QueryDataLayout.h"
#include "ThriftHandler/ee/Rendering/SQLSelectedTablesBuilder.h"

namespace QueryRenderer {

namespace {

bool is_poly_table(const decltype(TableDescriptor::tableId) table_id,
                   const Catalog_Namespace::Catalog& cat) {
  auto table_desc = cat.getMetadataForTable(table_id);
  if (!table_desc) {
    return false;
  }

  // get all column descriptors (public columns only)
  auto columnDescriptorList =
      cat.getAllColumnMetadataForTable(table_id, false, false, false);

  // count poly columns
  // the count may be useful later
  int numPolyColumns = 0;
  for (auto it = columnDescriptorList.begin(); it != columnDescriptorList.end(); ++it) {
    SQLTypes ct = (*it)->columnType.get_type();
    switch (ct) {
      case kPOLYGON:
      case kMULTIPOLYGON:
        numPolyColumns++;
      default:
        break;
    }
  }

  // did we find any?
  return (numPolyColumns > 0);
}

}  // namespace

RenderQueryRunner::RenderQueryRunner(
    MapDHandler& mapd_handler,
    MapDRenderHandler& mapd_render_handler,
    QueryRenderManager& render_manager,
    const std::shared_ptr<const RenderSession> render_session)
    : mapd_render_handler_(mapd_render_handler)
    , render_manager_(render_manager)
    , render_info_(std::move(render_session), {true})
    , render_query_exec_opts_({mapd_handler.mapd_parameters_,
                               mapd_handler.allow_multifrag_,
                               mapd_handler.allow_loop_joins_,
                               g_enable_watchdog,
                               g_enable_dynamic_watchdog,
                               g_dynamic_watchdog_time_limit,
                               mapd_handler.mapd_parameters_.gpu_input_mem_limit,
                               mapd_handler.jit_debug_}) {
  executor_ = Executor::getExecutor(
      render_session->getSessionInfo().getCatalog().getCurrentDB().dbId,
      mapd_handler.jit_debug_ ? "/tmp" : "",
      mapd_handler.jit_debug_ ? "mapdquery" : "",
      mapd_handler.mapd_parameters_,
      &render_manager_);
}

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
      true,  // true = force non-in-situ. This needs to be set for the parse/validate
      false);

  const auto& cat = render_info_.getSessionInfo().getCatalog();

  // TODO(croot): if we parse and execute, we're duplicating the parse_to_ra(...)
  // right now. This could be averted by moving query_ra outside and capture it in
  // the lambda be we need to be careful about the mult-layer case, so the
  // query_ra needs to be cleared out after every execution to clear it out before
  // the parse/execution of the next layer's query
  std::string query_ra;
  render_timer.query_parse_time_ms += measure<>::execution(
      [&]() { query_ra = mapd_render_handler_.parse_to_ra(query_str, render_info_); });

  QueryDataLayoutShPtr query_data_layout;
  ExecutionResult result{std::make_shared<ResultSet>(std::vector<TargetInfo>{},
                                                     ExecutorDeviceType::CPU,
                                                     QueryMemoryDescriptor(),
                                                     nullptr,
                                                     nullptr),
                         {}};
  render_timer.query_parse_time_ms += measure<>::execution([&]() {
    std::tie(result, query_data_layout) = getDataLayoutFromQuery(
        *executor_, render_info_, query_ra, render_query_exec_opts_);
  });

  // TODO(croot): note that the following is passing the query_data_layout as the
  // ssbo layout when a lines/polys render. Could there ever be a situation where
  // the data from the query for lines/polys could go in the vbo? If so, we need
  // to properly populate the vbo here then too.
  const bool is_notpolyline_render = render_query_type == RenderQuerySpecialtyType::NONE;
  return {render_info_.targets,
          getReferencedTablesFromRenderInfo(mapd_render_handler_,
                                            cat,
                                            query_str,
                                            render_info_,
                                            render_query_type,
                                            render_query_exec_opts_),
          (is_notpolyline_render ? query_data_layout : nullptr),
          (is_notpolyline_render ? nullptr : query_data_layout)};
}

RenderQueryExecuteData RenderQueryRunner::executeQuery(
    RenderQueryExecuteTimer& render_timer,
    const std::string& query_str,
    const JSONLocation* data_loc,
    const RenderQueryOptions& query_opts,
    const RenderQuerySpecialtyType render_query_type,
    bool force_non_in_situ_render) {
  // reset any layouts from prior executions
  // use more relaxed logic to disallow in-situ for polys
  // should be possible for points only, but not yet (breaks hit-testing)
  const bool disallow_in_situ_only_if_final_ED_is_aggregate =
      render_query_type == RenderQuerySpecialtyType::POLYS;

#ifndef HAVE_CUDA
  // in-situ possible only for points
  if (render_query_type != RenderQuerySpecialtyType::NONE) {
    force_non_in_situ_render = true;
  }

  // no CUDA at all
  render_info_.disableCudaBuffers();
#endif

  render_info_.reset(query_opts,
                     force_non_in_situ_render,
                     disallow_in_situ_only_if_final_ED_is_aggregate);

  // TODO(croot): if we parse and execute, we're duplicating the
  // parse_to_ra(...) right now. This could be averted by moving query_ra
  // outside and capture it in the lambda be we need to be careful about the
  // mult-layer case, so the query_ra needs to be cleared out after every
  // execution to clear it out before the parse/execution of the next layer's
  // query
  std::string query_ra;
  render_timer.query_parse_time_ms += measure<>::execution(
      [&]() { query_ra = mapd_render_handler_.parse_to_ra(query_str, render_info_); });

  // NOTE: render allocator only really needs to be initialized for in-situ queries, but
  // we won't know that until after the query is executed. Any hit initializing the
  // allocator for all queries should be negligible.
  // TODO(croot): could look into lazy initialization.
  initRenderAllocator(*this);

  return executeRenderQueryImpl(
      render_timer, query_str, query_ra, data_loc, render_query_type);
}

std::vector<int32_t> RenderQueryRunner::getStringIds(
    const std::string& col_name,
    const std::vector<std::string>& col_vals,
    const QueryDataLayout* query_data_layout,
    const ResultSet* results,
    const std::shared_ptr<RowSetMemoryOwner> row_set_mem_owner,
    const bool warn) const {
  return executor_->getStringIds(
      col_name, col_vals, query_data_layout, results, row_set_mem_owner, warn);
}

std::vector<std::string> RenderQueryRunner::getStringsFromIds(
    const std::string& col_name,
    const std::vector<int32_t>& ids,
    const QueryDataLayout* query_data_layout,
    const ResultSet* results,
    const std::shared_ptr<RowSetMemoryOwner> row_set_mem_owner) const {
  return executor_->getStringsFromIds(
      col_name, ids, query_data_layout, results, row_set_mem_owner);
}

ExecutionResult RenderQueryRunner::validateQuery(
    Executor& executor,
    RenderInfo& render_info,
    const std::string& query_ra,
    const RenderQueryExecutionOptions& render_query_exec_opts) {
  const auto& session_info = render_info.getSessionInfo();
  const auto [compilation_opts, execution_opts] =
      render_query_exec_opts.convertToRelAlgExecutorOptions(session_info, true);
  RelAlgExecutor ra_executor(&executor, session_info.getCatalog());
  return ra_executor.executeRelAlgQuery(
      query_ra, compilation_opts, execution_opts, &render_info);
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
  if (compilation_opts.device_type_ == ExecutorDeviceType::CPU &&
      render_info.useCudaBuffers()) {
    render_info.setForceNonInSituData();
  }
  if (leaf_aggregator) {
    const auto agg_result = leaf_aggregator->execute(
        &executor, session_info, query_ra, execution_opts, &render_info);
    return {std::move(agg_result.rs), std::move(agg_result.targets_meta)};
  }
  RelAlgExecutor ra_executor(&executor, session_info.getCatalog());
  return ra_executor.executeRelAlgQuery(
      query_ra, compilation_opts, execution_opts, &render_info);
}

RenderQueryExecuteData RenderQueryRunner::executeRenderQueryImpl(
    RenderQueryExecuteTimer& render_timer,
    const std::string& query_str,
    const std::string& query_ra,
    const JSONLocation* data_loc,
    const RenderQuerySpecialtyType render_query_type) {
  // now run the query
  auto rtnData = executeRenderQuery(mapd_render_handler_,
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

void RenderQueryRunner::initRenderAllocator(RenderQueryRunner& render_query_runner) {
  auto& render_info = render_query_runner.getRenderInfo();
  if (!render_info.render_allocator_map_ptr) {
#ifdef HAVE_CUDA
    auto& executor = render_query_runner.getExecutor();
    if (!executor.getCatalog()) {
      // the catalog needs to be set on the executor for the blockSize()/gridSize()
      // methods below to work.
      // This doesn't disrupt later attempts to setCatalog as that will just overwrite
      // this temp setting, and it appears 99.99% of the time the catalog will be the
      // same anyway.
      const auto& catalog = render_info.getSessionInfo().getCatalog();
      executor.setCatalog(&catalog);
    }

    render_info.render_allocator_map_ptr.reset(
        new RenderAllocatorMap(&render_query_runner.getRenderManager(),
                               executor.blockSize(),
                               executor.gridSize()));
#else   // !HAVE_CUDA
    render_info.render_allocator_map_ptr.reset(
        new RenderAllocatorMap(&render_query_runner.getRenderManager(), 0, 0));
#endif  // HAVE_CUDA
  }
}

SQLSelectedTableContainer RenderQueryRunner::getReferencedTablesFromRenderInfo(
    MapDRenderHandler& render_handler,
    const Catalog_Namespace::Catalog& cat,
    const std::string& query_str,
    const RenderInfo& render_info,
    const RenderQuerySpecialtyType render_query_type,
    const RenderQueryExecutionOptions& render_query_exec_opts) {
  // maintains the list of tables/views used in the query
  SQLSelectedTableContainer referenced_tables;

  // builds the list of tables/views and resolves views
  SQLSelectedTablesBuilder table_builder{
      render_handler, render_info, referenced_tables, render_query_exec_opts};

  if (render_query_type == RenderQuerySpecialtyType::POLYS) {
    const TableDescriptor* poly_td = nullptr;
    for (const auto& table_name : render_info.table_names) {
      const auto tablemeta = cat.getMetadataForTable(table_name);
      CHECK(tablemeta) << "Cant get metadata for table \"" << table_name << "\"";
      if (is_poly_table(tablemeta->tableId, cat)) {
        // NOTE: throwing std::runtime_erros, as this will be caught further up the
        // call stack and a TMapDException thrown instead
        if (poly_td) {
          throw std::runtime_error(
              "There are multiple poly tables referenced in the sql: \"" + query_str +
              "\". This is not yet supported");
        }
        CHECK(!tablemeta->isView);
        poly_td = tablemeta;
        continue;
      }

      table_builder.push_back(*tablemeta);
    }

    if (!poly_td) {
      throw std::runtime_error("There are no poly tables referenced in the sql: \"" +
                               query_str + "\". Cannot render poly.");
    }

    // make sure the primary poly table is in the first slot. This is necessary for
    // legacy poly cache rendering
    //
    // TODO(croot): remove this requirement if/when legacy poly cache is removed.
    table_builder.push_front(*poly_td);
  } else {
    for (const auto& table_name : render_info.table_names) {
      const auto tablemeta = cat.getMetadataForTable(table_name);
      CHECK(tablemeta) << "Cant get metadata for table \"" << table_name << "\"";
      table_builder.push_back(*tablemeta);
    }
  }

  return referenced_tables;
}

std::pair<ExecutionResult, QueryDataLayoutShPtr>
RenderQueryRunner::getDataLayoutFromQuery(
    Executor& executor,
    RenderInfo& render_info,
    const std::string& query_ra,
    const RenderQueryExecutionOptions render_query_exec_opts) {
  auto result = validateQuery(executor, render_info, query_ra, render_query_exec_opts);
  return std::make_pair(
      result,
      std::make_shared<QueryDataLayout>(&render_info.getSessionInfo().getCatalog(),
                                        render_info.targets,
                                        QueryDataLayout::LayoutType::INTERLEAVED,
                                        QueryDataLayout::query_sql_type_to_render_type));
}

RenderQueryExecuteData RenderQueryRunner::executeRenderQuery(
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

  // TODO(croot): have a utility function to execute queries, probably in MapDHandler
  // somewhere so that we don't have two execution paths. Right now there are 2, the
  // execution path for sql_execute, and the execution path for render_vega when there
  // are sql queries. A single place would be preferred so that there is only one place
  // to add new code and to keep the two paths in sync when executing queries (the flush
  // in execute_leaf_render_query would've been caught immediately had that been done)
  //
  // The two code paths were split because MapDHandler::sql_query_impl was designed to
  // work in the Thrift object space, where here we're not. So a proper utility function
  // would act as another layer of abstraction that MapDHandler::sql_query_impl would
  // call.

  auto clock_begin = timer_start();
  const auto exe_result =
      executeQuery(executor, render_info, nullptr, query_ra, render_query_exec_opts);

  // couldRunInSitu needs to be called directly after executeRelAlgQuery & before the
  // render...() calls below since the render() call can monkey with the render_info
  // state
  // TODO(croot): revisit this function so that it isn't stateful Perhaps a
  // finish_execution() method could be called at the conclusion of the
  // executeRelAlgQuery above that would handle copying state on whether the query
  // "could" be run in-situ
  const auto could_run_in_situ = render_info.couldRunInSitu();
  const auto& results = exe_result.getRows();

  // reduce execution time by the time spent during queue waiting
  int64_t execute_time_ms = timer_stop(clock_begin) - results->getQueueTime();
  render_timer.queue_time_ms += results->getQueueTime();

  auto referenced_tables = getReferencedTablesFromRenderInfo(render_handler,
                                                             cat,
                                                             query_str,
                                                             render_info,
                                                             render_query_type,
                                                             render_query_exec_opts);
  if (render_info.isPotentialInSituRender()) {
    // in-situ data
    render_info.setInSituDataIfUnset(true);
    switch (render_query_type) {
      case RenderQuerySpecialtyType::POLYS: {
#ifdef HAVE_CUDA
        auto rendered_results =
            executor.renderGeoInSitu(Executor::InSituGeoRenderType::kPOLYGONS,
                                     query_str,
                                     exe_result,
                                     session_info,
                                     1,
                                     data_loc,
                                     &render_info,
                                     referenced_tables.phys_tables[0].table_name);
        render_timer.render_time_ms += rendered_results->getRenderTime();
        render_timer.queue_time_ms += rendered_results->getQueueTime();
#else
        throw std::runtime_error("In-Situ Poly Rendering not supported!");
#endif
        break;
      }
      case RenderQuerySpecialtyType::LINES: {
#ifdef HAVE_CUDA
        auto rendered_results =
            executor.renderGeoInSitu(Executor::InSituGeoRenderType::kLINES,
                                     query_str,
                                     exe_result,
                                     session_info,
                                     1,
                                     data_loc,
                                     &render_info,
                                     referenced_tables.phys_tables[0].table_name);
        render_timer.render_time_ms += rendered_results->getRenderTime();
        render_timer.queue_time_ms += rendered_results->getQueueTime();
#else
        throw std::runtime_error("In-Situ Line Rendering not supported!");
#endif
        break;
      }
      case RenderQuerySpecialtyType::NONE: {
        auto rendered_results = executor.renderPointsInSitu(&render_info);
        render_timer.render_time_ms += rendered_results->getRenderTime();
        render_timer.queue_time_ms += rendered_results->getQueueTime();
        break;
      }
      default: {
        CHECK(false);
        break;
      }
    }
  } else if (!render_info.hasInSituData()) {
    // non-in-situ data
    switch (render_query_type) {
      case RenderQuerySpecialtyType::POLYS: {
        auto rendered_results =
            executor.renderPolygonsNonInSitu(query_str,
                                             exe_result,
                                             session_info,
                                             1,
                                             data_loc,
                                             &render_info,
                                             referenced_tables.phys_tables[0].table_name);
        render_timer.render_time_ms += rendered_results->getRenderTime();
        render_timer.queue_time_ms += rendered_results->getQueueTime();
        break;
      }
      case RenderQuerySpecialtyType::LINES: {
        auto rendered_results = executor.renderLinesNonInSitu(
            query_str, exe_result, session_info, 1, data_loc, &render_info);
        render_timer.render_time_ms += rendered_results->getRenderTime();
        render_timer.queue_time_ms += rendered_results->getQueueTime();
        break;
      }
      case RenderQuerySpecialtyType::NONE: {
        auto rendered_results = executor.renderPointsNonInSitu(
            query_str, exe_result, session_info, 1, data_loc, &render_info);
        render_timer.render_time_ms += rendered_results->getRenderTime();
        render_timer.queue_time_ms += rendered_results->getQueueTime();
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

  render_timer.query_execution_time_ms += execute_time_ms;

  return {{render_info.targets,
           std::move(referenced_tables),
           render_info.getQueryVboLayout(),
           render_info.getQuerySsboLayout()},
          results,
          render_info.hasInSituData(),
          could_run_in_situ,
          render_info.row_set_mem_owner};
}

}  // namespace QueryRenderer
