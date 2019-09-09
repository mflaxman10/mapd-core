#include "MapDRenderHandler.h"
#include <Shared/measure.h>
#include <Shared/scope.h>
#include "MapDServer.h"
#include "QueryEngine/Rendering/RenderInfo.h"
#include "gen-cpp/CalciteServer.h"

#ifdef HAVE_RENDERING
#include <QueryRenderer/Data/Utils.h>
#include <QueryRenderer/PendingRenderClosure.h>
#include <QueryRenderer/QueryDataLayout.h>
#include <QueryRenderer/QueryRenderManager.h>
#include <QueryRenderer/ThriftUtils.h>
#include <QueryRenderer/Utils/StringUtils.h>
#include <Shared/Rendering/HitTestTypes.h>
#include "Rendering/ProjHitTestColSqlBuilder.h"
#include "Rendering/SQLSelectedTablesBuilder.h"
#endif  // HAVE_RENDERING

namespace {
#ifdef HAVE_RENDERING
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

void init_render_allocator(RenderInfo& render_info,
                           QueryRenderer::QueryRenderManager* render_manager,
                           const MapDParameters& mapd_parameters) {
  if (!render_info.render_allocator_map_ptr) {
#ifdef HAVE_CUDA
    const auto& catalog = render_info.getSessionInfo().getCatalog();
    // NOTE: the following code calculating block_size_x &
    // grid_size_x was copied from Executor::blockSize() &
    // Executor::gridSize() respectively.
    // Had to pull that code out as the Executor might not
    // have been properly initialized with a catalog yet,
    // which is required
    const auto cuda_mgr = catalog.getDataMgr().getCudaMgr();
    CHECK(cuda_mgr);
    const auto& dev_props = cuda_mgr->getAllDeviceProperties();

    size_t t_cuda_block_size = mapd_parameters.cuda_block_size;
    size_t t_cuda_grid_size = mapd_parameters.cuda_grid_size;
    if (!t_cuda_block_size) {
      t_cuda_block_size = dev_props.front().maxThreadsPerBlock;
    }

    if (!t_cuda_grid_size) {
      t_cuda_grid_size = 2 * dev_props.front().numMPs;
    }

    render_info.render_allocator_map_ptr.reset(
        new RenderAllocatorMap(render_manager, t_cuda_block_size, t_cuda_grid_size));
#else   // !HAVE_CUDA
    render_info.render_allocator_map_ptr.reset(
        new RenderAllocatorMap(render_manager, 0, 0));
#endif  // HAVE_CUDA
  }
}

::QueryRenderer::SQLSelectedTableContainer getReferencedTablesFromRenderInfo(
    MapDHandler& mapd_handler,
    MapDRenderHandler& render_handler,
    const Catalog_Namespace::Catalog& cat,
    const std::string& query_str,
    const RenderInfo& render_info,
    const QueryRenderer::RenderQuerySpecialtyType render_query_type) {
  // maintains the list of tables/views used in the query
  ::QueryRenderer::SQLSelectedTableContainer referenced_tables;

  // builds the list of tables/views and resolves views
  ::QueryRenderer::SQLSelectedTablesBuilder table_builder{
      mapd_handler, render_handler, render_info, referenced_tables};

  if (render_query_type == QueryRenderer::RenderQuerySpecialtyType::POLYS) {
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

      table_builder.push_back(*tablemeta, render_info.getRenderQueryOpts());
    }

    if (!poly_td) {
      throw std::runtime_error("There are no poly tables referenced in the sql: \"" +
                               query_str + "\". Cannot render poly.");
    }

    // make sure the primary poly table is in the first slot. This is necessary for
    // legacy poly cache rendering
    //
    // TODO(croot): remove this requirement if/when legacy poly cache is removed.
    table_builder.push_front(*poly_td, render_info.getRenderQueryOpts());
  } else {
    for (const auto& table_name : render_info.table_names) {
      const auto tablemeta = cat.getMetadataForTable(table_name);
      CHECK(tablemeta) << "Cant get metadata for table \"" << table_name << "\"";
      table_builder.push_back(*tablemeta, render_info.getRenderQueryOpts());
    }
  }

  return referenced_tables;
}

std::pair<ExecutionResult, QueryRenderer::QueryDataLayoutShPtr> getDataLayoutFromQuery(
    MapDHandler& mapd_handler,
    Executor& executor,
    const Catalog_Namespace::Catalog& cat,
    RenderInfo& render_info,
    const std::string& query_ra) {
  CompilationOptions co = {ExecutorDeviceType::CPU,
                           true,
                           ExecutorOptLevel::Default,
                           g_enable_dynamic_watchdog};
  ExecutionOptions eo = {
      false,
      mapd_handler.allow_multifrag_,
      false,  // TODO(croot): can we just do an explain-only here (set this to true?)
              // that may be possible, but one caveat, as of 02/15/2018 is line 1205
              // in RelAlgExecutor.cpp (inside RelAlgExecutor::executeSort), which
              // when explain is turned on, the sort returns the result without
              // the target meta info. I don't know why this is, but the render relys
              // on that meta info. So, in order to not disturb the other places where
              // not returning target meta info is required in the explain sort, we
              // can change that line to only do that if there is no render_info,
              // otherwise just return the source_result in that code. Then we can
              // probably set this to true and do an explain only.
      true,
      g_enable_watchdog,
      mapd_handler.jit_debug_,
      true,
      g_enable_dynamic_watchdog,
      g_dynamic_watchdog_time_limit,
      false,
      false,
      mapd_handler.mapd_parameters_.gpu_input_mem_limit};

  RelAlgExecutor ra_executor(&executor, cat);
  auto result = ra_executor.executeRelAlgQuery(query_ra, co, eo, &render_info);
  return std::make_pair(
      result,
      QueryRenderer::QueryDataLayoutShPtr(new QueryRenderer::QueryDataLayout(
          &cat,
          render_info.targets,
          QueryRenderer::QueryDataLayout::LayoutType::INTERLEAVED,
          QueryRenderer::QueryDataLayout::query_sql_type_to_render_type)));
}

QueryRenderer::RenderQueryExecuteData execute_render_query(
    MapDHandler& mapd_handler,
    MapDRenderHandler& render_handler,
    QueryRenderer::RenderQueryExecuteTimer& render_timer,
    const std::string& query_ra,
    const std::string& query_str,
    Executor& executor,
    const ::QueryRenderer::JSONLocation* data_loc,
    RenderInfo& render_info,
    const QueryRenderer::RenderQuerySpecialtyType render_query_type =
        QueryRenderer::RenderQuerySpecialtyType::NONE) {
  const auto& session_info = render_info.getSessionInfo();
  const auto& cat = session_info.getCatalog();

  // TODO(croot): have a utility function to execute queries, probably in MapDHandler
  // somewhere so that we don't have two execution paths. Right now there are 2, the
  // execution path for sql_execute, and the execution path for render_vega when there are
  // sql queries. A single place would be preferred so that there is only one place to add
  // new code and to keep the two paths in sync when executing queries (the flush in
  // execute_leaf_render_query would've been caught immediately had that been done)
  //
  // The two code paths were split because MapDHandler::sql_query_impl was designed to
  // work in the Thrift object space, where here we're not. So a proper utility function
  // would act as another layer of abstraction that MapDHandler::sql_query_impl would
  // call.

  RelAlgExecutor ra_executor(&executor, cat);
  auto clock_begin = timer_start();
  CompilationOptions co = {session_info.get_executor_device_type(),
                           true,
                           ExecutorOptLevel::Default,
                           g_enable_dynamic_watchdog};
  ExecutionOptions eo = {false,
                         mapd_handler.allow_multifrag_,
                         false,
                         mapd_handler.allow_loop_joins_,
                         g_enable_watchdog,
                         mapd_handler.jit_debug_,
                         false,
                         g_enable_dynamic_watchdog,
                         g_dynamic_watchdog_time_limit,
                         false,
                         false,
                         mapd_handler.mapd_parameters_.gpu_input_mem_limit};
  if (co.device_type_ == ExecutorDeviceType::CPU && render_info.useCudaBuffers()) {
    render_info.setForceNonInSituData();
  }
  const auto exe_result = ra_executor.executeRelAlgQuery(query_ra, co, eo, &render_info);

  // couldRunInSitu needs to be called directly after executeRelAlgQuery & before the
  // render...() calls below since the render() call can monkey with the render_info state
  // TODO(croot): revisit this function so that it isn't stateful Perhaps a
  // finish_execution() method could be called at the conclusion of the executeRelAlgQuery
  // above that would handle copying state on whether the query "could" be run in-situ
  const auto could_run_insitu = render_info.couldRunInSitu();
  const auto& results = exe_result.getRows();

  // reduce execution time by the time spent during queue waiting
  int64_t execute_time_ms = timer_stop(clock_begin) - results->getQueueTime();
  render_timer.queue_time_ms += results->getQueueTime();

  auto referenced_tables = getReferencedTablesFromRenderInfo(
      mapd_handler, render_handler, cat, query_str, render_info, render_query_type);
  if (render_info.isPotentialInSituRender()) {
    // in-situ data
    render_info.setInSituDataIfUnset(true);
    switch (render_query_type) {
      case QueryRenderer::RenderQuerySpecialtyType::POLYS: {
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
      case QueryRenderer::RenderQuerySpecialtyType::LINES: {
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
      case QueryRenderer::RenderQuerySpecialtyType::NONE: {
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
      case QueryRenderer::RenderQuerySpecialtyType::POLYS: {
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
      case QueryRenderer::RenderQuerySpecialtyType::LINES: {
        auto rendered_results = executor.renderLinesNonInSitu(
            query_str, exe_result, session_info, 1, data_loc, &render_info);
        render_timer.render_time_ms += rendered_results->getRenderTime();
        render_timer.queue_time_ms += rendered_results->getQueueTime();
        break;
      }
      case QueryRenderer::RenderQuerySpecialtyType::NONE: {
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

  return {render_info.targets,
          std::move(referenced_tables),
          render_info.getQueryVboLayout(),
          render_info.getQuerySsboLayout(),
          results,
          render_info.hasInSituData(),
          could_run_insitu,
          render_info.row_set_mem_owner};
}

std::string build_hittest_projection_query(
    const Catalog_Namespace::Catalog& cat,
    const QueryRenderer::TableId table_id,
    const std::unordered_map<std::string, int64_t> rowid_info,
    const std::vector<std::string>& col_names) {
  auto td = cat.getMetadataForTable(table_id);
  CHECK(td) << "Table doesn't exist for table_id: " << table_id;

  // TODO(alex): fix potential SQL injection issues?
  auto projection = boost::algorithm::join(col_names, ", ");

  CHECK_GT(rowid_info.size(), 0u);

  auto itr = rowid_info.begin();
  std::string filter = "(" + itr->first + "=" + std::to_string(itr->second);
  while (++itr != rowid_info.end()) {
    filter += " AND " + itr->first + "=" + std::to_string(itr->second);
  }
  filter += ")";

  // TODO(croot): what about non-projection queries?
  // TODO(croot): what about poly tables?
  return "SELECT " + projection + " FROM " + td->tableName + " WHERE " + filter;
}

#ifdef MAPD_EDITION_EE
bool is_aggregate_query(const std::string& query_ra,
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

QueryRenderer::RenderQueryExecuteData execute_agg_render_query(
    MapDHandler& mapd_handler,
    MapDRenderHandler& render_handler,
    QueryRenderer::RenderQueryExecuteTimer& render_timer,
    const std::string& query_ra,
    const std::string& query_str,
    Executor& executor,
    const ::QueryRenderer::JSONLocation* data_loc,
    RenderInfo& render_info,
    const QueryRenderer::RenderQuerySpecialtyType render_query_type) {
  const auto& session_info = render_info.getSessionInfo();
  const auto& cat = session_info.getCatalog();

  const auto clock_begin = timer_start();
  ExecutionOptions eo = {false,
                         mapd_handler.allow_multifrag_,
                         false,
                         mapd_handler.allow_loop_joins_,
                         g_enable_watchdog,
                         mapd_handler.jit_debug_,
                         false,
                         g_enable_dynamic_watchdog,
                         g_dynamic_watchdog_time_limit,
                         false,
                         false,
                         mapd_handler.mapd_parameters_.gpu_input_mem_limit};
  auto& leaf_aggregator = mapd_handler.leaf_aggregator_;
  const auto agg_result =
      leaf_aggregator.execute(&executor, session_info, query_ra, eo, &render_info);
  const ExecutionResult exe_result(std::move(agg_result.rs),
                                   std::move(agg_result.targets_meta));
  auto execute_time_ms = timer_stop(clock_begin);

  const auto& results = exe_result.getRows();

  // reduce execution time by the time spent during queue waiting
  execute_time_ms -= results->getQueueTime();
  render_timer.queue_time_ms += results->getQueueTime();

  CHECK(!render_info.hasInSituData());
  std::shared_ptr<ResultSet> rendered_results;
  switch (render_query_type) {
    case QueryRenderer::RenderQuerySpecialtyType::POLYS: {
      auto referenced_tables = getReferencedTablesFromRenderInfo(
          mapd_handler, render_handler, cat, query_str, render_info, render_query_type);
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
    case QueryRenderer::RenderQuerySpecialtyType::LINES:
      rendered_results = executor.renderLinesNonInSitu(
          query_str, exe_result, session_info, 1, data_loc, &render_info);
      break;
    case QueryRenderer::RenderQuerySpecialtyType::NONE:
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

  return {
      render_info.targets,
      std::move(getReferencedTablesFromRenderInfo(
          mapd_handler, render_handler, cat, query_str, render_info, render_query_type)),
      render_info.getQueryVboLayout(),
      render_info.getQuerySsboLayout(),
      results,
      render_info.hasInSituData(),
      false,  // distributed agg queries can never run in-situ
      render_info.row_set_mem_owner};
}

QueryRenderer::RenderQueryExecuteData execute_leaf_render_query(
    MapDHandler& mapd_handler,
    MapDRenderHandler& render_handler,
    const std::string& query_ra,
    Executor& executor,
    ::QueryRenderer::QueryRenderManager& render_manager,
    RenderInfo& render_info,
    const std::string& query_str,
    const ::QueryRenderer::JSONLocation* data_loc,
    QueryRenderer::RenderQueryExecuteTimer& render_timer,
    const QueryRenderer::RenderQuerySpecialtyType render_query_type) {
  const auto& session_info = render_info.getSessionInfo();
  if (is_aggregate_query(query_ra, session_info)) {
    // not doing any aggregated rendering on the leaves
    // but we need to grab the resulting column types from the
    // query for proper validation
    const auto& cat = session_info.getCatalog();
    ::QueryRenderer::QueryDataLayoutShPtr query_data_layout;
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
          getDataLayoutFromQuery(mapd_handler, executor, cat, render_info, query_ra);
      init_render_allocator(render_info, &render_manager, mapd_handler.mapd_parameters_);
      CHECK(render_info.render_allocator_map_ptr);
      render_info.render_allocator_map_ptr->setDataLayout(query_data_layout);
    });

    // TODO(croot): Improve the logic here to determine what's determined an agg query
    // and what's not.
    return QueryRenderer::RenderQueryExecuteData(
        render_info.targets,
        getReferencedTablesFromRenderInfo(
            mapd_handler, render_handler, cat, query_str, render_info, render_query_type),
        query_data_layout,
        nullptr,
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
        render_info.row_set_mem_owner);
  }

  init_render_allocator(render_info, &render_manager, mapd_handler.mapd_parameters_);

  // When we get to this point we know we're on a leaf, and we know we're about to
  // execute a query, so we need to flush the leaf's pending executions to clear
  // out any previously run queries that might have failed in the aggregator but
  // haven't been flushed yet. Without doing this, if a sql query was run right before
  // this and failed with an error in the aggregator, we could hang when attempting to
  // acquire the execution lock when executing this query.
  CHECK(mapd_handler.leaf_handler_);
  CHECK(g_cluster);
  CHECK(!mapd_handler.leaf_aggregator_.leafCount());
  PendingExecutionClosure::flush();

  // TODO(croot): could there ever be a case where after the above flush and before the
  // executor locks the mutex execute_mutex_ in the following execute_render_query call
  // where something slips in and grabs that lock first and doesn't clean it up? I
  // believe all those cases should be fixed with the try/except in
  // PendingExecutionClosure::executeNextStep, but not 100% sure.
  auto rtnData = execute_render_query(mapd_handler,
                                      render_handler,
                                      render_timer,
                                      query_ra,
                                      query_str,
                                      executor,
                                      data_loc,
                                      render_info,
                                      render_query_type);

  CHECK_GT(rtnData.query_parse_data.referenced_tables.phys_tables.size(), 0u);

  return rtnData;
}

void convert_raw_pixel_data(TRawPixelData& thrift_raw_pixel_data,
                            const QueryRenderer::RawRenderData& raw_render_data) {
  thrift_raw_pixel_data.width = raw_render_data.width;
  thrift_raw_pixel_data.height = raw_render_data.height;
  for (auto& passItr : raw_render_data.passData) {
    TRawRenderPassDataResult thrift_pass_data;
    thrift_pass_data.num_pixel_channels = passItr.second.numPixelChannels;
    thrift_pass_data.num_pixel_samples = passItr.second.numPixelSamples;

    thrift_pass_data.pixels =
        std::string((char*)&passItr.second.pixels[0],
                    passItr.second.pixels.size() *
                        sizeof(decltype(passItr.second.pixels)::value_type));
    thrift_pass_data.row_ids_A =
        std::string((char*)&passItr.second.rowIdsA[0],
                    passItr.second.rowIdsA.size() *
                        sizeof(decltype(passItr.second.rowIdsA)::value_type));
    thrift_pass_data.row_ids_B =
        std::string((char*)&passItr.second.rowIdsB[0],
                    passItr.second.rowIdsB.size() *
                        sizeof(decltype(passItr.second.rowIdsB)::value_type));
    thrift_pass_data.table_ids =
        std::string((char*)&passItr.second.tableIds[0],
                    passItr.second.tableIds.size() *
                        sizeof(decltype(passItr.second.tableIds)::value_type));
    thrift_pass_data.accum_data =
        std::string((char*)&passItr.second.accumData[0],
                    passItr.second.accumData.size() *
                        sizeof(decltype(passItr.second.accumData)::value_type));

    thrift_raw_pixel_data.render_pass_map.insert(
        {passItr.first, std::move(thrift_pass_data)});
  }
}

#else
void throw_distributed_render_disabled() {
  throw std::runtime_error(
      "Distributed rendering is only available in the Enterprise Edition.");
}
#endif  // MAPD_EDITION_EE
#else
void throw_render_disabled() {
  throw std::runtime_error("Backend rendering is disabled.");
}
#endif  // HAVE_RENDERING
}  // namespace

MapDRenderHandler::MapDRenderHandler(MapDHandler* mapd_handler,
                                     const size_t render_mem_bytes,
                                     const size_t render_poly_cache_bytes,
                                     const int num_gpus,
                                     const int start_gpu,
                                     const bool enable_auto_clear_render_mem,
                                     const int render_oom_retry_threshold,
                                     const MapDParameters mapd_parameters)
    : mapd_handler_(mapd_handler)
    , enable_auto_clear_render_mem_(enable_auto_clear_render_mem)
    , render_oom_retry_threshold_(render_oom_retry_threshold)
    , mapd_parameters_(mapd_parameters) {
#ifdef HAVE_RENDERING
  CHECK(mapd_handler_);
  // TODO(croot): remove the cpu_mode_only_ rendering restriction
  // when cpu-mode with hardware accelerated rendering
  // or cpu-mode with software rendering is supported.
  if (!mapd_handler->cpu_mode_only_) {
    render_manager_ = std::make_unique<::QueryRenderer::QueryRenderManager>(
        mapd_handler->data_mgr_->getCudaMgr(),
        num_gpus,
        start_gpu,
        render_mem_bytes,
        render_poly_cache_bytes,
        500,
        4);
  } else {
#ifdef HAVE_CUDA
    // TODO(adb): Right now the system will not revert to CUDA-disabled rendering on a
    // CUDA enabled build. The reason for this is all of the methods that bypass CUDA
    // integration are tagged with the `HAVE_CUDA` flag -- if the `HAVE_CUDA` flag is
    // enabled and rendering is activated, we expect to have access to CUDA buffers, etc.
    // See issue #1131
    throw std::runtime_error(
        "Backend rendering in CPU-only mode is currently unsupported.");
#else
    // NOTE(adb): Currently forcing numgpus to be 1 if cuda is disabled. We won't know if
    // EGL supports device enumeration until after this point, and if device enumeration
    // is not supported this value needs to be 1.
    render_manager_.reset(new ::QueryRenderer::QueryRenderManager(
        nullptr, 1, 0, render_mem_bytes, render_poly_cache_bytes, 500, 4));
#endif  // HAVE_CUDA
  }
#else
  throw_render_disabled();
#endif  // HAVE_RENDERING
}

MapDRenderHandler::~MapDRenderHandler() {}

void MapDRenderHandler::disconnect(const TSessionId& session) {
#ifdef HAVE_RENDERING
  std::lock_guard<std::mutex> render_lock(render_mutex_);
  if (render_manager_->hasSessionId(session)) {
    render_manager_->removeSessionId(session);
  }
#endif  // HAVE_RENDERING
}

void MapDRenderHandler::render_vega(
    TRenderResult& _return,
    const std::shared_ptr<Catalog_Namespace::SessionInfo> session_info,
    const int64_t widget_id,
    const std::string& vega_json,
    const int32_t compression_level,
    const std::string& nonce) {
#ifdef HAVE_RENDERING
  _return.execution_time_ms = 0;
  _return.render_time_ms = 0;
  _return.nonce = nonce;

  std::lock_guard<std::mutex> render_lock(render_mutex_);

  LOG(INFO) << "render_vega :" << *session_info << ":widget_id:" << widget_id
            << ":compression_level:" << compression_level << ":vega_json:" << vega_json
            << ":nonce:" << nonce;
  ScopeGuard log_at_exit = [&_return, &nonce] {
    LOG(INFO) << "render_vega-COMPLETED nonce:" << nonce
              << " Total Execution: " << _return.execution_time_ms
              << " (ms), Total Render: " << _return.render_time_ms << " (ms)";
  };

  CHECK(session_info);
  const auto& cat = session_info->getCatalog();
  auto executor = Executor::getExecutor(cat.getCurrentDB().dbId,
                                        mapd_handler_->jit_debug_ ? "/tmp" : "",
                                        mapd_handler_->jit_debug_ ? "mapdquery" : "",
                                        mapd_handler_->mapd_parameters_,
                                        render_manager_.get());
  CHECK(executor);

  auto& leaf_aggregator = mapd_handler_->leaf_aggregator_;
  auto render_session = std::make_shared<const ::QueryRenderer::RenderSession>(
      session_info, static_cast<::QueryRenderer::WidgetId>(widget_id));

  auto query_parse_cb =
      [this, &cat, &render_session](
          QueryRenderer::RenderQueryExecuteTimer& render_timer,
          Executor* executor,
          const std::string& query_str,
          const ::QueryRenderer::JSONLocation* data_loc,
          const RenderQueryOptions& query_opts,
          const QueryRenderer::RenderQuerySpecialtyType render_query_type =
              QueryRenderer::RenderQuerySpecialtyType::NONE) {
        CHECK(render_query_type == ::QueryRenderer::RenderQuerySpecialtyType::POLYS)
            << "pre-parse of the render-queries are currently only supported for POLYS";

        // TODO(croot):
        // If we do a pre-parse of the query, we don't need to re-gather data, like the
        // referenced tables, during the execution of the query. We should find a way
        // that these parse-steps can be ignored during execution (and re-use the
        // RenderQueryParseData generated here during the execution)
        RenderInfo render_info(render_session,
                               query_opts,
                               true);  // true = force non-in-situ. This needs to be set

        // TODO(croot): if we parse and execute, we're duplicating the parse_to_ra(...)
        // right now. This could be averted by moving query_ra outside and capture it in
        // the lambda be we need to be careful about the mult-layer case, so the
        // query_ra needs to be cleared out after every execution to clear it out before
        // the parse/execution of the next layer's query
        std::string query_ra;
        render_timer.query_parse_time_ms += measure<>::execution(
            [&]() { query_ra = parse_to_ra(query_str, render_info); });

        ::QueryRenderer::QueryDataLayoutShPtr query_data_layout;
        ExecutionResult result{std::make_shared<ResultSet>(std::vector<TargetInfo>{},
                                                           ExecutorDeviceType::CPU,
                                                           QueryMemoryDescriptor(),
                                                           nullptr,
                                                           nullptr),
                               {}};
        render_timer.query_parse_time_ms += measure<>::execution([&]() {
          std::tie(result, query_data_layout) = getDataLayoutFromQuery(
              *mapd_handler_, *executor, cat, render_info, query_ra);
        });

        // TODO(croot): note that the following is passing the query_data_layout as the
        // ssbo layout when a lines/polys render. Could there ever be a situation where
        // the data from the query for lines/polys could go in the vbo? If so, we need
        // to properly populate the vbo here then too.
        const bool is_notpolyline_render =
            render_query_type == ::QueryRenderer::RenderQuerySpecialtyType::NONE;
        return ::QueryRenderer::RenderQueryParseData(
            render_info.targets,
            getReferencedTablesFromRenderInfo(
                *mapd_handler_, *this, cat, query_str, render_info, render_query_type),
            (is_notpolyline_render ? query_data_layout : nullptr),
            (is_notpolyline_render ? nullptr : query_data_layout));
      };

  auto render_request_info = check_oom_w_retry(*this, [&](const size_t retry_cnt) {
    // NOTE: need to put the render_info in this try block so that it is properly
    // destroyed before exception handling. This is to ensure that the render_allocator
    // unmaps its buffers beforehand as cleanly as possible.
    RenderQueryOptions render_opts = {true};
    auto render_info = std::make_unique<RenderInfo>(render_session, render_opts);

    if (leaf_aggregator.leafCount() > 0) {
#ifdef MAPD_EDITION_EE
      return leaf_aggregator.render(
          vega_json,
          nonce,
          executor.get(),
          render_manager_.get(),
          render_info.get(),
          query_parse_cb,
          [this, &cat, &render_info](
              QueryRenderer::RenderQueryExecuteTimer& render_timer,
              Executor* executor,
              const std::string& query_str,
              const ::QueryRenderer::JSONLocation* data_loc,
              const RenderQueryOptions& query_opts,
              const QueryRenderer::RenderQuerySpecialtyType render_query_type =
                  QueryRenderer::RenderQuerySpecialtyType::NONE,
              bool force_noninsitu_render = false) {
            // reset any layouts from prior executions
            // use more relaxed logic to disallow in-situ for polys
            // should be possible for points only, but not yet (breaks hit-testing)
            const bool disallow_in_situ_only_if_final_ED_is_aggregate =
                render_query_type == QueryRenderer::RenderQuerySpecialtyType::POLYS;
            render_info->reset(query_opts,
                               disallow_in_situ_only_if_final_ED_is_aggregate);

            std::string query_ra;
            render_timer.query_parse_time_ms += measure<>::execution(
                [&]() { query_ra = parse_to_ra(query_str, *render_info); });

            init_render_allocator(
                *render_info, render_manager_.get(), mapd_handler_->mapd_parameters_);
            CHECK(render_info->render_allocator_map_ptr);

            if (!is_aggregate_query(query_ra, render_info->getSessionInfo())) {
              ::QueryRenderer::QueryDataLayoutShPtr query_data_layout;
              ExecutionResult result{
                  std::make_shared<ResultSet>(std::vector<TargetInfo>{},
                                              ExecutorDeviceType::CPU,
                                              QueryMemoryDescriptor(),
                                              nullptr,
                                              nullptr),
                  {}};

              // be sure to force non-in-situ data in this case
              render_info->setForceNonInSituData();
              auto execution_time = measure<>::execution([&]() {
                std::tie(result, query_data_layout) = getDataLayoutFromQuery(
                    *mapd_handler_, *executor, cat, *render_info, query_ra);

                render_info->render_allocator_map_ptr->setDataLayout(query_data_layout);
              });
              render_timer.query_execution_time_ms += execution_time;

              if (render_query_type == QueryRenderer::RenderQuerySpecialtyType::LINES) {
                // For lines, we force all queries to be non-in-situ, but in
                // distributed, we still render non-agg queries directly on the leaves.
                // So, in order for hit-testing to work appropriately, we need to tell
                // the caller that there were results, and that it didn't run in-situ
                // but it could run in-situ. This will store the empty results in the
                // query cache for hit-testing which can then be appropriately handled
                // in get_result_row_for_pixel.
                return QueryRenderer::RenderQueryExecuteData(
                    render_info->targets,
                    getReferencedTablesFromRenderInfo(*mapd_handler_,
                                                      *this,
                                                      cat,
                                                      query_str,
                                                      *render_info,
                                                      render_query_type),
                    query_data_layout,
                    nullptr,
                    result.getRows(),
                    false,  // set in-situ flag to false
                    true,
                    render_info->row_set_mem_owner);
              }

              // TODO(croot): Improve the logic here to determine what's determined an
              // agg query and what's not.
              return QueryRenderer::RenderQueryExecuteData(
                  render_info->targets,
                  getReferencedTablesFromRenderInfo(*mapd_handler_,
                                                    *this,
                                                    cat,
                                                    query_str,
                                                    *render_info,
                                                    render_query_type),
                  query_data_layout,
                  nullptr,
                  result.getRows(),
                  true,
                  true,
                  render_info->row_set_mem_owner);
            }

            render_info->setInSituDataIfUnset(false);
            if (render_query_type == QueryRenderer::RenderQuerySpecialtyType::NONE) {
              init_render_allocator(
                  *render_info, render_manager_.get(), mapd_handler_->mapd_parameters_);
            }

            auto rtnData = execute_agg_render_query(*mapd_handler_,
                                                    *this,
                                                    render_timer,
                                                    query_ra,
                                                    query_str,
                                                    *executor,
                                                    data_loc,
                                                    *render_info,
                                                    render_query_type);

            CHECK_GT(rtnData.query_parse_data.referenced_tables.phys_tables.size(), 0u);
            return rtnData;
          },
          compression_level,
          true);
#else
        throw_distributed_render_disabled();
#endif  // MAPD_EDITION_EE
    } else {
      return render_manager_->runRenderRequest(
          vega_json,
          executor.get(),
          render_info.get(),
          query_parse_cb,
          [this, &render_info](
              QueryRenderer::RenderQueryExecuteTimer& render_timer,
              Executor* executor,
              const std::string& query_str,
              const QueryRenderer::JSONLocation* data_loc,
              const RenderQueryOptions& query_opts,
              const QueryRenderer::RenderQuerySpecialtyType render_query_type =
                  QueryRenderer::RenderQuerySpecialtyType::NONE,
              bool force_noninsitu_render = false) {
            // reset any layouts from prior executions
            // use more relaxed logic to disallow in-situ for polys
            // should be possible for points only, but not yet (breaks hit-testing)
            const bool disallow_in_situ_only_if_final_ED_is_aggregate =
                render_query_type == QueryRenderer::RenderQuerySpecialtyType::POLYS;
            render_info->reset(query_opts,
                               disallow_in_situ_only_if_final_ED_is_aggregate);

            // TODO(croot): if we parse and execute, we're duplicating the
            // parse_to_ra(...) right now. This could be averted by moving query_ra
            // outside and capture it in the lambda be we need to be careful about the
            // mult-layer case, so the query_ra needs to be cleared out after every
            // execution to clear it out before the parse/execution of the next layer's
            // query
            std::string query_ra;
            render_timer.query_parse_time_ms += measure<>::execution(
                [&]() { query_ra = parse_to_ra(query_str, *render_info); });

#ifndef HAVE_CUDA
            // in-situ possible only for points
            if (render_query_type != QueryRenderer::RenderQuerySpecialtyType::NONE) {
              force_noninsitu_render = true;
            }

            // no CUDA at all
            render_info->disableCudaBuffers();
#endif

            // if we're trying in-situ, init the render allocator, otherwise force
            // non-in-situ
            init_render_allocator(
                *render_info, render_manager_.get(), mapd_handler_->mapd_parameters_);
            if (force_noninsitu_render) {
              render_info->setForceNonInSituData();
            }

            // now run the query
            auto rtnData = execute_render_query(*mapd_handler_,
                                                *this,
                                                render_timer,
                                                query_ra,
                                                query_str,
                                                *executor,
                                                data_loc,
                                                *render_info,
                                                render_query_type);

            CHECK_GT(rtnData.query_parse_data.referenced_tables.phys_tables.size(), 0u);
            return rtnData;
          },
          compression_level,
          true);
    }
  });

  _return.execution_time_ms = render_request_info.total_execution_time_ms;
  _return.render_time_ms = render_request_info.total_render_time_ms;
  _return.image = boost::get<std::string>(render_request_info.renderData);
  _return.vega_metadata = render_manager_->serializeToVega(*render_session);
#else
  throw_render_disabled();
#endif  // HAVE_RENDERING
}

void MapDRenderHandler::start_render_query(TPendingRenderQuery& _return,
                                           const TSessionId& session,
                                           const int64_t widget_id,
                                           const int16_t node_idx,
                                           const std::string& vega_json) {
#ifdef HAVE_RENDERING
#ifdef MAPD_EDITION_EE
  if (mapd_handler_->leaf_aggregator_.leafCount() > 0) {
    throw std::runtime_error("start_render_query() can only be called on leaf nodes.");
  }

#ifndef HAVE_CUDA
  throw std::runtime_error(
      "Backend rendering in Distributed CPU-only mode is currently unsupported.");
#endif
  // TODO(croot): do we need to lock the render_mutex_ here?
  const auto session_ptr = mapd_handler_->get_session_copy_ptr(session);
  start_render_query_impl_(
      _return,
      std::make_shared<const ::QueryRenderer::RenderSession>(session_ptr, widget_id),
      node_idx,
      vega_json);
#else
  throw_distributed_render_disabled();
#endif  // MAPD_EDITION_EE
#else
  throw_render_disabled();
#endif  // HAVE_RENDERING
}

#ifdef HAVE_RENDERING
void MapDRenderHandler::start_render_query_impl_(
    TPendingRenderQuery& _return,
    std::shared_ptr<const ::QueryRenderer::RenderSession> render_session,
    const int16_t node_idx,
    const std::string& vega_json,
    const int64_t requested_render_id) {
  CHECK(render_session);
  CHECK(render_session->session_info);
  const auto& cat = render_session->session_info->getCatalog();

  auto executor = Executor::getExecutor(cat.getCurrentDB().dbId,
                                        mapd_handler_->jit_debug_ ? "/tmp" : "",
                                        mapd_handler_->jit_debug_ ? "mapdquery" : "",
                                        mapd_handler_->mapd_parameters_,
                                        render_manager_.get());
  CHECK(executor);

  auto ra_executor = std::make_unique<RelAlgExecutor>(executor.get(), cat);
  RenderQueryOptions render_opts = {false};
  auto render_info = std::make_unique<RenderInfo>(render_session, render_opts);

  auto closure = ::QueryRenderer::PendingRenderClosure::create(
      node_idx,
      ra_executor,
      render_manager_.get(),
      vega_json,
      render_info,
      [this](const Catalog_Namespace::SessionInfo& session_info,
             RenderInfo* render_info,
             QueryRenderer::RenderQueryExecuteTimer& render_timer,
             Executor* executor,
             const std::string& query_str,
             const ::QueryRenderer::JSONLocation* data_loc,
             const RenderQueryOptions& query_opts,
             QueryRenderer::RenderQuerySpecialtyType render_query_type =
                 QueryRenderer::RenderQuerySpecialtyType::NONE) {
        CHECK(render_query_type == ::QueryRenderer::RenderQuerySpecialtyType::POLYS)
            << "pre-parse of the render-queries are currently only supported for POLYS";

        // TODO(croot):
        // If we do a pre-parse of the query, we don't need to re-gather data, like the
        // referenced tables, during the execution of the query. We should find a way
        // that these parse-steps can be ignored during execution (and re-use the
        // RenderQueryParseData generated here during the execution)
        RenderInfo custom_render_info(
            render_info->render_session,
            query_opts,
            true);  // true = force non-in-situ. This needs to be set. This is why we're
                    // creating a new render_info obj

        // TODO(croot): if we parse and execute, we're duplicating the parse_to_ra(...)
        // right now. This could be averted by moving query_ra outside and capture it in
        // the lambda be we need to be careful about the mult-layer case, so the
        // query_ra needs to be cleared out after every execution to clear it out before
        // the parse/execution of the next layer's query
        std::string query_ra;
        render_timer.query_parse_time_ms += measure<>::execution(
            [&]() { query_ra = parse_to_ra(query_str, custom_render_info); });

        ::QueryRenderer::QueryDataLayoutShPtr query_data_layout;
        ExecutionResult result{std::make_shared<ResultSet>(std::vector<TargetInfo>{},
                                                           ExecutorDeviceType::CPU,
                                                           QueryMemoryDescriptor(),
                                                           nullptr,
                                                           nullptr),
                               {}};
        render_timer.query_parse_time_ms += measure<>::execution([&]() {
          std::tie(result, query_data_layout) =
              getDataLayoutFromQuery(*mapd_handler_,
                                     *executor,
                                     session_info.getCatalog(),
                                     custom_render_info,
                                     query_ra);
        });

        // TODO(croot): note that the following is passing the query_data_layout as the
        // ssbo layout when a lines/polys render. Could there ever be a situation where
        // the data from the query for lines/polys could go in the vbo? If so, we need
        // to properly populate the vbo here then too.
        const bool is_notpolyline_render =
            render_query_type == ::QueryRenderer::RenderQuerySpecialtyType::NONE;
        return ::QueryRenderer::RenderQueryParseData(
            custom_render_info.targets,
            getReferencedTablesFromRenderInfo(*mapd_handler_,
                                              *this,
                                              session_info.getCatalog(),
                                              query_str,
                                              custom_render_info,
                                              render_query_type),
            (is_notpolyline_render ? query_data_layout : nullptr),
            (is_notpolyline_render ? nullptr : query_data_layout));
      },
      [this](const Catalog_Namespace::SessionInfo& session_info,
             RenderInfo* render_info,
             QueryRenderer::RenderQueryExecuteTimer& render_timer,
             Executor* executor,
             const std::string& query_str,
             const ::QueryRenderer::JSONLocation* data_loc,
             const RenderQueryOptions& query_opts,
             QueryRenderer::RenderQuerySpecialtyType render_query_type =
                 QueryRenderer::RenderQuerySpecialtyType::NONE,
             bool force_noninsitu_render = false) {
        // reset any layouts from prior executions
        // use more relaxed logic to disallow in-situ for polys
        // should be possible for points only, but not yet (breaks hit-testing)
        const bool disallow_in_situ_only_if_final_ED_is_aggregate =
            render_query_type == QueryRenderer::RenderQuerySpecialtyType::POLYS;
        render_info->reset(query_opts, disallow_in_situ_only_if_final_ED_is_aggregate);

        // if we're trying in-situ, init the render allocator, otherwise force
        // non-in-situ
        if (force_noninsitu_render) {
          render_info->setForceNonInSituData();
        }

        std::string query_ra;
        render_timer.query_parse_time_ms += measure<>::execution(
            [&]() { query_ra = parse_to_ra(query_str, *render_info); });

        return execute_leaf_render_query(*mapd_handler_,
                                         *this,
                                         query_ra,
                                         *executor,
                                         *render_manager_,
                                         *render_info,
                                         query_str,
                                         data_loc,
                                         render_timer,
                                         render_query_type);
      },
      requested_render_id);
  _return.id = closure->getId();
}

#endif  // HAVE_RENDERING

void MapDRenderHandler::execute_next_render_step(
    TRenderStepResult& _return,
    const TPendingRenderQuery& pending_render,
    const TRenderAggDataMap& merged_data) {
#ifdef HAVE_RENDERING
#ifdef MAPD_EDITION_EE
  if (mapd_handler_->leaf_aggregator_.leafCount() > 0) {
    throw std::runtime_error(
        "render_vega_raw_pixels() can only be called on leaf nodes.");
  }

  auto merged_agg_data = ::QueryRenderer::convertThriftAggDataMap(merged_data);

  int64_t node_idx;
  std::shared_ptr<const ::QueryRenderer::RenderSession> render_session;
  std::string vega_json;
  std::tie(node_idx, render_session, vega_json) =
      ::QueryRenderer::PendingRenderClosure::getClosureDetailsById(pending_render.id);
  auto step_result =
      check_oom_w_retry(*this, [&](const size_t retry_cnt) -> decltype(auto) {
        if (retry_cnt > 0) {
          // Doing a retry, which means the previous render closure should've been
          // removed. We'll need to start the render from scratch, so re-start the pending
          // render closure here, reusing the old id.
          CHECK(!::QueryRenderer::PendingRenderClosure::hasClosureById(pending_render.id))
              << pending_render.id;
          TPendingRenderQuery pending_render_restart;
          start_render_query_impl_(pending_render_restart,
                                   render_session,
                                   node_idx,
                                   vega_json,
                                   pending_render.id);
          CHECK_EQ(pending_render_restart.id, pending_render.id);
        }
        return ::QueryRenderer::PendingRenderClosure::executeNextStep(pending_render.id,
                                                                      merged_agg_data);
      });

  if (!step_result.finished()) {
    CHECK_EQ(boost::get<std::string>(step_result.render_request_info.renderData), "");
    const auto map_byte_sz =
        convertAggDataMapForThrift(_return.merge_data, step_result.merge_data);
    if (map_byte_sz) {
      if (map_byte_sz > MapDHandler::max_bytes_for_thrift()) {
        throw std::runtime_error(
            "Render aggregator data map is too big to transfer to aggregator. Data "
            "size: " +
            std::to_string(map_byte_sz) + " bytes. Max size: " +
            std::to_string(MapDHandler::max_bytes_for_thrift()) + " bytes.");
      }
      LOG(INFO) << "Render aggregated data serialized to " << map_byte_sz
                << " bytes for id: " << pending_render.id;
    }
  } else {
    convert_raw_pixel_data(_return.raw_pixel_data,
                           boost::get<::QueryRenderer::RawRenderData>(
                               step_result.render_request_info.renderData));
  }

  _return.execution_time_ms = step_result.render_request_info.total_execution_time_ms;
  _return.render_time_ms = step_result.render_request_info.total_render_time_ms;
#else
  throw_distributed_render_disabled();
#endif  // MAPD_EDITION_EE
#else
  throw_render_disabled();
#endif  // HAVE_RENDERING
}

std::string MapDRenderHandler::dump_table_col_names(
    const VegaTableColNamesMap& table_col_names) {
  std::ostringstream oss;
  for (const auto table_col : table_col_names) {
    oss << ":" << table_col.first;
    for (const auto col : table_col.second) {
      oss << "," << col;
    }
  }
  return oss.str();
}

void MapDRenderHandler::get_result_row_for_pixel(
    TPixelTableRowResult& _return,
    const std::shared_ptr<Catalog_Namespace::SessionInfo> session_info,
    const int64_t widget_id,
    const TPixel& pixel,
    const VegaTableColNamesMap& table_col_names,
    const bool column_format,
    const int32_t pixelRadius,
    const std::string& nonce) {
#ifdef HAVE_RENDERING
  auto stdlog = STDLOG(session_info, "pixelRadius", pixelRadius, "nonce", nonce);
  _return.nonce = nonce;
  std::lock_guard<std::mutex> render_lock(render_mutex_);
  CHECK(session_info);

  LOG(INFO) << "get_result_row_for_pixel :" << *session_info << ":widget_id:" << widget_id
            << ":pixel.x:" << pixel.x << ":pixel.y:" << pixel.y
            << ":column_format:" << column_format << ":pixel_radius:" << pixelRadius
            << ":table_col_names" << dump_table_col_names(table_col_names)
            << ":nonce:" << nonce;

  int64_t total_time = 0;
  ScopeGuard log_at_exit = [&total_time, &nonce] {
    LOG(INFO) << "get_result_row_for_pixel-COMPLETED nonce:" << nonce
              << ", Execute Time: " << total_time << " (ms)";
  };

  total_time = measure<>::execution([&]() {
    auto& cat = session_info->getCatalog();
    auto executor = Executor::getExecutor(cat.getCurrentDB().dbId,
                                          "",
                                          "",
                                          mapd_handler_->mapd_parameters_,
                                          render_manager_.get());
    CHECK(executor && render_manager_);
    auto render_session = std::make_shared<const ::QueryRenderer::RenderSession>(
        session_info, static_cast<::QueryRenderer::WidgetId>(widget_id));

    _return.pixel = pixel;

    if (!render_manager_->hasRenderSession(*render_session)) {
      _return.table_id = {-1};
      _return.row_id = {-1};
      _return.vega_table_name = "";
      return;
    }

    render_manager_->setActiveRenderSession(*render_session);

    int32_t table_id;
    int64_t row_id;
    std::string vega_table_name;
    int16_t node_idx;
    std::tie(table_id, row_id, vega_table_name, node_idx) =
        render_manager_->getIdAt(pixel.x, pixel.y, pixelRadius);

    _return.vega_table_name = vega_table_name;
    _return.table_id = {table_id};
    _return.row_id = {row_id};

    // NOTE: -1 for table_id or row_id indicates nothing was hit
    // Table ids < -1 are for cached non-projection queries.
    // Table ids >= 0 are for projection queries and actually
    // reference database table ids.
    if (table_id != -1 && row_id >= 0) {
      TQueryResult ret;
      ret.row_set.is_columnar = column_format;

      auto& leaf_aggregator = mapd_handler_->leaf_aggregator_;
      bool isCache =
          (table_id < 0);  // Table ids < -1 indicate rendered non-projection queries.
                           // The results of these queries may be cached, and if not
                           // cached, then the queries will be re-run here.

      std::function<TQueryResult(const std::string&, const uint16_t)>
          execute_query_on_leaf;
      if (leaf_aggregator.leafCount() > 0) {
        execute_query_on_leaf = [&session_info, &leaf_aggregator](
                                    const std::string& query_str,
                                    const uint16_t node_idx) {
#ifdef MAPD_EDITION_EE
          CHECK(node_idx >= 0 &&
                static_cast<size_t>(node_idx) < leaf_aggregator.leafCount())
              << "Attempting to hit test in a distributed network failed - leaf index: "
              << node_idx << ", number of leaves: " << leaf_aggregator.leafCount()
              << ", sql: " << query_str;
          return leaf_aggregator.forwardQueryToLeaf(*session_info, query_str, node_idx);
#else
          throw_distributed_render_disabled();
          return TQueryResult();
#endif  // MAPD_EDITION_EE
        };
      }

      if (isCache) {
        if (leaf_aggregator.leafCount() > 0 &&
            node_idx != ::QueryRenderer::QueryRenderManager::kAggregatorNodeIndex) {
#ifdef MAPD_EDITION_EE
          // We've hit a pixel that was rendered by a leaf, so redistribute the hit-test
          // to that leaf
          _return = leaf_aggregator.getResultRowForPixelOnLeaf(*render_session,
                                                               pixel,
                                                               table_col_names,
                                                               column_format,
                                                               pixelRadius,
                                                               nonce,
                                                               node_idx);
#else
          throw_distributed_render_disabled();
#endif
        } else {
          // All render queries should now be cached in some way. Non-insitu queries will
          // have their result sets stored, whereas insisu queries will not. In-situ
          // queries however will have additional bit-shift offset data supplied to handle
          // multiple-rowids (to support join hit-testing).
          auto itr = table_col_names.find(vega_table_name);
          if (itr == table_col_names.end() || itr->second.empty()) {
            return;
          }

          ExecutionResult result{std::make_shared<ResultSet>(std::vector<TargetInfo>{},
                                                             ExecutorDeviceType::CPU,
                                                             QueryMemoryDescriptor(),
                                                             nullptr,
                                                             nullptr),
                                 {}};

          // Now grab all the relevant query and rowid info from the initial hit-test
          // info. We'll need the result set (if it exists), the result targets, all the
          // relevant table info from the query, all the unpacked rowids, and whether the
          // query is a projection query. The projection query bool is used to determine
          // whether we can use the unpacked rowids to back-reference into the existing
          // tables for more column information.

          // NOTE: we're grabbing the result set with the
          // appropriate geo return type (if results have geo)
          // TODO(croot): handle other geo return types here, such as geojson

          // NOTE(scb): removed GeoReturnType since we are always passed WktString and it
          // was forcing inclusion of the massive ResultSet.h in QueryRenderManager.h just
          // to get the enum declaration! In the future if we need this enum it needs to
          // be handled differently.
          auto hittest_cache_results = render_manager_->getQueryCacheResults(
              cat, table_id, row_id /*, ResultSet::GeoReturnType::WktString*/);

          // TODO(croot): use c++17 structured bindings to flatten this
          auto& query_str = hittest_cache_results.query_str;
          auto result_row_ptr = hittest_cache_results.result_set_ptr;
          const auto& result_targets = hittest_cache_results.result_targets;
          auto& all_table_info = hittest_cache_results.hittest_table_info;
          CHECK_GT(all_table_info.size(), 0u);
          auto is_projection_query = hittest_cache_results.is_projection_query;

          if (!result_row_ptr || !result_targets.size()) {
            // cached results don't exist for the query.
            throw std::runtime_error(
                "Cannot retrieve results for query \"" + query_str +
                "\". The results have not been cached for hit-testing.");
          }

          const bool has_rows =
              !result_row_ptr->isExplain() && !result_row_ptr->definitelyHasNoRows();

          // (comment moved here from further down)
          // support the different ways columns can be projected, such as
          // AS and Functions/Expressions
          // For example, "conv_4326_900913_x(lon) AS x" is a legal
          // column projection, and we need to support it here.
          // TODO(croot): may need to properly support expressions
          // TODO(se) 7/16/19
          // 99% convinced you always want the "x" in all cases
          // see later comment
          // why are there three separate matches here
          // why capture the thing before the "AS" at all?
          // also, changed regex strings to literals to allow
          // removal of the double-backslashes, for easier
          // cut-and-pasting into regexr.com (!)

          // match "column AS x"
          static std::regex projectAsRegex(
              R"(\s*(\w+)\s+as\s+(\w+)\s*)",
              std::regex_constants::ECMAScript | std::regex_constants::icase);
          // match "table.column AS x"
          static std::regex projectAsWithDotRegex(
              R"(\s*([\w.]+)\s+as\s+(\w+)\s*)",
              std::regex_constants::ECMAScript | std::regex_constants::icase);
          // match "function(column) AS x"
          static std::regex funcProjectAsRegex(
              R"(\s*(\w+\s*\(.*\))\s+as\s+(\w+)\s*)",
              std::regex_constants::ECMAScript | std::regex_constants::icase);

          std::smatch projectAsMatch;

          size_t i;
          TRow trow;

          std::unordered_map<const ::QueryRenderer::HitTestTableInfo*,
                             std::vector<std::string>>
              unused_projected_cols;
          std::unordered_map<const ::QueryRenderer::HitTestTableInfo*,
                             std::vector<size_t>>
              unused_projected_col_idx;

          // TODO(croot): we can remove the need for this isPolyQueryCache()
          // when we fully add the geo column to the render query sql.
          // Until then, we still need this logic.
          // TODO(croot): Perhaps better logic would be:
          // If no geo column exists, check the back-referenced rowid column
          // with the primary table name. If that rowid column came from the
          // same primary table, we can do a back-reference lookup to get the geom.
          // Again, if geo is in the column, we wouldn't need to do this.
          bool isPolyCache = render_manager_->isPolyQueryCache(table_id);

          // iterate through the columns requested by the user, and look for
          // it in the generated results (results are either cached or generated
          // by the above query)
          // If the particular column is not found, then keep those as we'll
          // run a final query to get those columns for a specific rowid of
          // the original table
          for (size_t idx = 0; idx < itr->second.size(); ++idx) {
            std::string colName = itr->second[idx];

            // check for colName being a projection "something AS x"
            // and replace with just the "x"
            if (std::regex_match(colName, projectAsMatch, projectAsRegex)) {
              // @TODO(se)
              // 99% convinced that this should also be [2] but not gonna
              // change it as don't know how to invoke this variant, and
              // there could be some other witchcraft going on
              // Immerse will always send "table.column" so we should be
              // good for normal usage
              colName = projectAsMatch[1];
            } else if (std::regex_match(colName, projectAsMatch, projectAsWithDotRegex)) {
              colName = projectAsMatch[2];
            } else if (std::regex_match(colName, projectAsMatch, funcProjectAsRegex)) {
              colName = projectAsMatch[2];
            }

            // iterate through results to see if we've already generated results
            // for this particular column.
            const Analyzer::ColumnVar* col_var = nullptr;
            for (i = 0; i < result_targets.size(); ++i) {
              auto target = result_targets[i];
              CHECK(target) << "Undefined target at idx " << i;
              if (target->get_resname() == colName) {
                // found the column
                if (!has_rows) {
                  // if the hit-test query doesn't have rows, we'll need to generate a
                  // simple projection query (i.e. "SELECT col1, col2 FROM <table> where
                  // rowid=<rowid>") to extract the data from a table. So let's get at the
                  // original column data for this target. However, we can only support
                  // columns that reference a single table for now. For example, if we
                  // have a column from a join query that references columns from each
                  // table in the join, then we'll throw an error.
                  auto expr = target->get_expr();
                  CHECK(expr) << "No expr for target: " << target->toString();
                  std::set<const Analyzer::ColumnVar*,
                           bool (*)(const Analyzer::ColumnVar*,
                                    const Analyzer::ColumnVar*)>
                      colvar_set(Analyzer::ColumnVar::colvar_comp);
                  expr->collect_column_var(colvar_set, false);
                  if (!colvar_set.empty()) {
                    col_var = *(colvar_set.begin());
                    const auto table_id = col_var->get_table_id();
                    if (static_cast<size_t>(std::count_if(
                            colvar_set.begin(),
                            colvar_set.end(),
                            [table_id](const auto col_var_ptr) {
                              return col_var_ptr->get_table_id() == table_id;
                            })) != colvar_set.size()) {
                      throw std::runtime_error(
                          "Column \"" + colName + "\" from the query \"" + query_str +
                          "\" references columns from separate tables. Hit-testing "
                          "columns of this type is not currently supported");
                    }
                  }
                }
                break;
              }
            }

            if (has_rows && i != result_targets.size()) {
              // Found the colum in the generated results, so convert it
              // into the return format expected

              if (ret.row_set.row_desc.empty()) {
                ret.row_set.row_desc.resize(itr->second.size());
              }
              const auto& target_entry = *result_targets[i];
              const auto expr = target_entry.get_expr();
              CHECK(expr) << "Invalid target entry " << target_entry.get_resname()
                          << " at idx " << i;
              const auto& type_info = expr->get_type_info();
              ret.row_set.row_desc[idx] = mapd_handler_->convert_target_metainfo(
                  TargetMetaInfo(target_entry.get_resname(), type_info), idx);

              if (column_format) {
                if (ret.row_set.columns.empty()) {
                  ret.row_set.columns.resize(itr->second.size());
                }
                const auto crt_row = result_row_ptr->getRowAt(row_id);
                if (crt_row.empty()) {
                  throw std::runtime_error(
                      "get_result_row_for_pixel(): invalid result entry id " +
                      std::to_string(row_id) + " for query \"" + query_str +
                      "\" at pixel [" + std::to_string(pixel.x) + ", " +
                      std::to_string(pixel.y) + "].");
                }
                TColumn tcol;
                mapd_handler_->value_to_thrift_column(crt_row[i], type_info, tcol);
                ret.row_set.columns[idx] = tcol;
              } else {
                if (trow.cols.empty()) {
                  trow.cols.resize(itr->second.size());
                }
                const auto crt_row = result_row_ptr->getRowAt(row_id);
                if (crt_row.empty()) {
                  throw std::runtime_error(
                      "get_result_row_for_pixel(): invalid result entry id " +
                      std::to_string(row_id) + " for query \"" + query_str +
                      "\" at pixel [" + std::to_string(pixel.x) + ", " +
                      std::to_string(pixel.y) + "].");
                }
                trow.cols[idx] = mapd_handler_->value_to_thrift(crt_row[i], type_info);
              }
            } else if (is_projection_query || isPolyCache) {
              // TODO(croot): handle custom projections of existing columns. For
              // example, if the original SQL was something like this: "SELECT lon as x,
              // lat as y
              // ... FROM ... WHERE ..." and the column expression supplied by the user
              // for the hit-test was this: "conv_4326_900913_x(x) as new_x", we should
              // be able to run that expression using the expression from the original
              // query as an argument with the rowid sql. Using the example here, that
              // would ultimately equate to "SELECT conv_4326_900913_x(lon) as new_x
              // WHERE rowid=<>", but it's difficult to decipher whether the intent is
              // custom expressions against columns from the original query, or legacy
              // expressions. Best way to determine this is to check whether the expr
              // supplied by the user is found in the original sql, but as immerse only
              // generates legacy expressions, this isn't necessary currently.
              auto table_ptr_to_use = &(*all_table_info.begin());
              if (col_var) {
                auto& all_table_by_id =
                    all_table_info.get<::QueryRenderer::HitTestTableInfo::IdTag>();
                auto table_itr = all_table_by_id.find(col_var->get_table_id());
                if (table_itr != all_table_by_id.end()) {
                  table_ptr_to_use = &(*table_itr);
                }
              }
              if (projectAsMatch.empty() && i != result_targets.size()) {
                auto expr = result_targets[i]->get_expr();
                CHECK(expr) << "Invalid target entry " << result_targets[i]->get_resname()
                            << " at idx " << i;

                // TODO(croot): this could be overkill. A regex on the original query
                // would be "safer", and perhaps easier, as it would assure that the
                // reconstruction of the SQL for the column would be intact, whereas the
                // sql builder is prone to bugs and incompleteness. However, I was
                // scared off from doing that due to how complex the regex would need to
                // be to handle the embedded, hierarchical nature of all the sql
                // expression possibilities, but it may not be all that bad. My
                // regex-foo is just not very strong.
                ProjHitTestColSqlBuilder sql_builder(cat, *expr, colName);
                unused_projected_cols[table_ptr_to_use].emplace_back(sql_builder.build());
              } else {
                if (projectAsMatch.empty()) {
                  // TODO(croot): this does not handle the case where the user is
                  // requesting a column that exists in multiple tables from the query. To
                  // resolve this arbitrary column, the user would need to supply the
                  // column like this: <table>.<column>, but this is not supported yet.
                  auto table_itr =
                      std::find_if(all_table_info.begin(),
                                   all_table_info.end(),
                                   [&cat, &colName](const auto table_info_ptr) {
                                     return table_info_ptr.hasColumn(cat, colName);
                                   });

                  if (table_itr == all_table_info.end()) {
                    throw std::runtime_error(
                        "Cannot find the column " + colName +
                        " in any of the hit-test tables from query \"" + query_str +
                        "\".");
                  }
                  table_ptr_to_use = &(*table_itr);
                }
                unused_projected_cols[table_ptr_to_use].emplace_back(itr->second[idx]);
              }
              unused_projected_col_idx[table_ptr_to_use].emplace_back(idx);
            } else {
              throw std::runtime_error("Cannot find column " + colName +
                                       " in hit-test cache for query \"" + query_str +
                                       "\".");
            }
          }

          // Run a final query to generate results of the columns that weren't found
          // in the original render query.
          // Requires a rowid column of a reference-able table for backreferencing.
          if (is_projection_query || isPolyCache) {
            auto rowidRegex = HitTestTypes::get_rowid_regex();
            std::smatch rowidMatch;

            // if the hit-test cache has results, build up all the rowid columns for
            // back-referencing
            std::vector<std::pair<const Analyzer::TargetEntry*, size_t>> rowid_targets;
            if (has_rows) {
              for (size_t i = 0; i < result_targets.size(); ++i) {
                if (std::regex_match(
                        result_targets[i]->get_resname(), rowidMatch, rowidRegex)) {
                  rowid_targets.emplace_back(result_targets[i].get(), i);
                }
              }
            }

            for (auto item : unused_projected_cols) {
              auto& hittest_table_info = *item.first;

              std::string hittest_query_str;
              if (has_rows) {
                // the rowids needed to do queries against the original tables haven't
                // been found yet. Look for it in the results. This can happen if a query
                // could run in-situ but was forced non-insitu for some reason.

                // copies the rowid column-name -> rowid number map
                // this is required because we'll be modifying the rowid item in that map
                // here
                decltype(hittest_table_info.col_rowid_map) col_rowid_map_copy;
                for (auto& rowid_item : rowid_targets) {
                  // checking that the table is an owner of this result target. Ownership
                  // is determined by checking whether the result_target is just a simple
                  // alias of a column in a physical table or if the result target is
                  // actually referenced by a view.
                  auto owning_col_name = hittest_table_info.table_info.getOwningColName(
                      cat, *rowid_item.first);

                  if (!owning_col_name && isPolyCache && rowid_targets.size() == 1 &&
                      unused_projected_cols.size() == 1 &&
                      hittest_table_info.col_rowid_map.size() == 1 &&
                      rowid_item.first->get_resname() ==
                          hittest_table_info.col_rowid_map.begin()->first) {
                    // Handle the case where we have a legacy poly render query with
                    // multiple steps, and therefore the table id associated with a rowid
                    // column via target Exprs comes back negative. In this case, if the
                    // number of rowid columns in the results is 1 and there is only 1
                    // table in the query, we can assume they're associated with each
                    // other. The only way they wouldn't be would be if the user did
                    // something like "SELECT 1 as rowid, ... FROM ... WHERE ...".
                    // Something like this would table break in a number of places.
                    //
                    // This is a bit of a hacky place to put this, and would better to
                    // have this special case handled outside this loop, but as it's
                    // only legacy poly-cache, it's not worth the effort for cleaner
                    // code for deprecated, non-performance-critical code. This can be
                    // removed when the legacy poly cache is fully purged.
                    owning_col_name = rowid_item.first->get_resname();
                  }

                  if (owning_col_name) {
                    // verified that a rowid column belongs to this particular table.
                    // Extract the result of the rowid projection from the results to use
                    // in the hit-test query
                    auto col_rowid_itr =
                        hittest_table_info.col_rowid_map.find(*owning_col_name);
                    CHECK(col_rowid_itr != hittest_table_info.col_rowid_map.end())
                        << hittest_table_info.table_info.table_name << ":"
                        << *owning_col_name << " - " << rowid_item.first->get_resname();
                    const auto crt_row = result_row_ptr->getRowAt(col_rowid_itr->second);
                    if (crt_row.empty()) {
                      throw std::runtime_error("Invalid hit-test result index " +
                                               std::to_string(col_rowid_itr->second) +
                                               " for column \"" + col_rowid_itr->first +
                                               "\" in render query \"" + query_str +
                                               "\" at pixel [" + std::to_string(pixel.x) +
                                               ", " + std::to_string(pixel.y) + "].");
                    }

                    const auto scalar_val =
                        boost::get<ScalarTargetValue>(&crt_row[rowid_item.second]);
                    CHECK(scalar_val)
                        << "\"" + col_rowid_itr->first + "\" is not a scalar column";
                    const auto int_val = boost::get<int64_t>(scalar_val);
                    CHECK(int_val)
                        << "\"" + col_rowid_itr->first + "\" must be an integer";

                    col_rowid_map_copy[col_rowid_itr->first] = *int_val;
                  }
                }

                // all rowid columns must be accounted for
                if (col_rowid_map_copy.size() !=
                    hittest_table_info.col_rowid_map.size()) {
                  throw std::runtime_error(
                      "Not all rowid columns are accounted for when hit-testing query "
                      "\"" +
                      query_str + "\". " +
                      std::to_string(hittest_table_info.col_rowid_map.size()) +
                      " rowid columns expected, but found " +
                      std::to_string(col_rowid_map_copy.size()) +
                      " rowid columns in the result for table \"" +
                      hittest_table_info.getTableNameRef() + "\".");
                }

                hittest_query_str =
                    build_hittest_projection_query(cat,
                                                   hittest_table_info.getTableId(),
                                                   col_rowid_map_copy,
                                                   item.second);
              } else {
                hittest_query_str =
                    build_hittest_projection_query(cat,
                                                   hittest_table_info.getTableId(),
                                                   hittest_table_info.col_rowid_map,
                                                   item.second);
              }

              TQueryResult tmpResult;
              if (leaf_aggregator.leafCount() > 0) {
                CHECK(node_idx >= 0 &&
                      static_cast<size_t>(node_idx) < leaf_aggregator.leafCount())
                    << "Attempting to hit test in a distributed network failed - leaf "
                       "index: "
                    << node_idx << ", number of leaves: " << leaf_aggregator.leafCount()
                    << ", cached sql: \"" << query_str << "\". Is aggregator node? "
                    << (node_idx ==
                                QueryRenderer::QueryRenderManager::kAggregatorNodeIndex
                            ? "true"
                            : "false");
                tmpResult = execute_query_on_leaf(hittest_query_str, node_idx);
              } else {
                auto query_state = mapd_handler_->create_query_state(
                    session_info, std::move(hittest_query_str));
                stdlog.setQueryState(query_state);
                mapd_handler_->sql_execute_impl(tmpResult,
                                                query_state->createQueryStateProxy(),
                                                column_format,
                                                nonce,
                                                ExecutorDeviceType::CPU,
                                                -1,
                                                -1);
              }

              // build out the results of from the hit-test query, placed in the
              // appropriate slot index
              auto proj_col_itr = unused_projected_col_idx.find(&hittest_table_info);
              CHECK(proj_col_itr != unused_projected_col_idx.end());
              CHECK_EQ(tmpResult.row_set.row_desc.size(), proj_col_itr->second.size());
              CHECK(column_format || tmpResult.row_set.rows.size() == 1)
                  << "column_format: " << column_format
                  << ", row size: " << tmpResult.row_set.rows.size();

              if (ret.row_set.row_desc.empty()) {
                ret.row_set.row_desc.resize(itr->second.size());
              }
              for (i = 0; i < proj_col_itr->second.size(); ++i) {
                auto idx = proj_col_itr->second[i];
                ret.row_set.row_desc[idx] = tmpResult.row_set.row_desc[i];

                if (column_format) {
                  if (ret.row_set.columns.empty()) {
                    ret.row_set.columns.resize(itr->second.size());
                  }
                  ret.row_set.columns[idx] = tmpResult.row_set.columns[i];
                } else {
                  // NOTE: already checked that the number of rows in tmp result is 1
                  CHECK(!trow.cols.empty());
                  trow.cols[idx] = tmpResult.row_set.rows[0].cols[i];
                }
              }
            }
          }

          if (!trow.cols.empty()) {
            ret.row_set.rows.push_back(trow);
          }
          _return.row_set = ret.row_set;
        }
      } else {
        // TODO(croot): this should now be deprecated. Throw deprecation warning or
        // remove?
        auto itr = table_col_names.find(vega_table_name);
        if (itr == table_col_names.end()) {
          return;
        }
        auto query_str = build_hittest_projection_query(
            cat, table_id, {{"rowid", row_id}}, itr->second);

        if (leaf_aggregator.leafCount() > 0) {
          ret = execute_query_on_leaf(query_str, node_idx);
        } else {
          auto query_state =
              mapd_handler_->create_query_state(session_info, std::move(query_str));
          stdlog.setQueryState(query_state);
          mapd_handler_->sql_execute_impl(ret,
                                          query_state->createQueryStateProxy(),
                                          column_format,
                                          nonce,
                                          ExecutorDeviceType::CPU,
                                          -1,
                                          -1);
        }
        _return.row_set = ret.row_set;
      }
    }
  });
#else
  throw_render_disabled();
#endif  // HAVE_RENDERING
}

void MapDRenderHandler::clear_gpu_memory() {
#ifdef HAVE_RENDERING
  std::lock_guard<std::mutex> render_lock(render_mutex_);
  clear_gpu_memory_impl();
#endif  // HAVE_RENDERING
}

void MapDRenderHandler::clear_gpu_memory_impl() {
#ifdef HAVE_RENDERING
  CHECK(render_manager_);
  LOG(INFO) << "clearing render context/memory on gpus "
            << QueryRenderer::to_string(render_manager_->getAllGpuIds());
  render_manager_->clearGpuMemory();
#endif  // HAVE_RENDERING
}

void MapDRenderHandler::clear_cpu_memory() {
#ifdef HAVE_RENDERING
  std::lock_guard<std::mutex> render_lock(render_mutex_);
  CHECK(render_manager_);
  render_manager_->clearCpuMemory();
#endif  // HAVE_RENDERING
}

::QueryRenderer::QueryRenderManager* MapDRenderHandler::get_render_manager() {
#ifdef HAVE_RENDERING
  return render_manager_.get();
#else
  return nullptr;
#endif  // HAVE_RENDERING
}

void MapDRenderHandler::handle_ddl(Parser::DDLStmt* ddl) {
#ifdef HAVE_RENDERING
  std::lock_guard<std::mutex> render_lock(render_mutex_);
  CHECK(render_manager_);
  // NOTE: the deletePolyTableCache() call used below silently returns
  // if the table doesn't exist. So there's no need to check if the table
  // deleted existed in the cache or was a poly table.
  if (auto stmtp = dynamic_cast<Parser::DropTableStmt*>(ddl)) {
    // a table was successfully dropped. let's clear out all global render caches
    // associated with the table
    // NOTE: There's no way to check if the table dropped here was a poly table
    // because the deletion was successful by the time this code is reached,
    // so the catalog has already removed it's reference of the table.
    // The deletePolyTableCache call here silently returns if the table doesn't
    // exist in the cache, so we can just call it regardless of the table..

    // TODO(croot): We need to handle delineating on the db
    const auto tableptr = stmtp->get_table();
    if (tableptr) {
      render_manager_->deletePolyTableCache(*tableptr);
    }
  } else if (auto stmtp = dynamic_cast<Parser::TruncateTableStmt*>(ddl)) {
    const auto tableptr = stmtp->get_table();
    if (tableptr) {
      render_manager_->deletePolyTableCache(*tableptr);
    }
  } else if (auto stmtp = dynamic_cast<Parser::RenameTableStmt*>(ddl)) {
    // TODO(croot): we should just rename any cache entry, but we'll just
    // delete for now since a rename API doesn't currently exist in the poly cache
    const auto tableptr = stmtp->get_prev_table();
    if (tableptr) {
      render_manager_->deletePolyTableCache(*tableptr);
    }
  } else if (auto stmtp = dynamic_cast<Parser::CopyTableStmt*>(ddl)) {
    // Likely appending rows to a table, so need to invalidate any existing poly
    // caches.
    const auto& table = stmtp->get_table();
    if (table.size()) {
      render_manager_->deletePolyTableCache(table);
    }
  }
#endif  // HAVE_RENDERING
}

void MapDRenderHandler::shutdown() {
#ifdef HAVE_RENDERING
  render_manager_.reset();
#endif
}

std::string MapDRenderHandler::parse_to_ra(const std::string& query_str,
                                           RenderInfo& render_info) {
  auto query_state =
      mapd_handler_->create_query_state(render_info.getSessionInfoPtr(), query_str);
  return mapd_handler_->parse_to_ra(query_state->createQueryStateProxy(),
                                    query_str,
                                    {},
                                    boost::none,
                                    mapd_parameters_,
                                    &render_info);
}
