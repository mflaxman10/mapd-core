#include "ExecuteRenderInterface/RenderQueryUtils/RenderQueryRunner.h"

#include "ExecuteRenderInterface/RenderQueryUtils/NonInsituQueryClassifier.h"
#include "ExecuteRenderInterface/RenderQueryUtils/RelScanTree.h"
#include "ExecuteRenderInterface/RenderQueryUtils/RenderQueryRunnerAgg.h"
#include "ExecuteRenderInterface/RenderQueryUtils/RenderRelAlgUtils.h"
#include "ExecuteRenderInterface/RenderQueryUtils/RenderResultProcessor.h"
#include "ExecuteRenderInterface/RenderQueryUtils/SQLSelectedTablesBuilder.h"
#include "LockMgr/LockMgr.h"
#include "QueryEngine/RelAlgDag.h"
#include "QueryEngine/RelAlgExecutor.h"
#include "QueryRenderer/Data/Utils.h"
#include "QueryRenderer/QueryDataLayout.h"
#include "Shared/measure.h"
#include "ThriftHandler/DBHandler.h"

namespace QueryRenderer {

namespace {

const StringDictionaryProxy& get_string_dict_proxy_for_column(
    const Catalog_Namespace::Catalog& catalog,
    const QueryDataLayout& query_data_layout,
    const std::string& column_name,
    const ResultSet& results) {
  auto const& col_type_info = query_data_layout.getAttrSQLTypeInfoRef(column_name);
  if (!col_type_info.is_string() || col_type_info.get_compression() != kENCODING_DICT) {
    throw std::runtime_error(
        "The column alias \"" + column_name +
        "\" is not a dictionary-encoded string column. Cannot get string ids.");
  }
  const auto& dict_key = col_type_info.getStringDictKey();

  auto row_set_mem_owner = results.getRowSetMemOwner();
  if (!row_set_mem_owner) {
    throw std::runtime_error(
        "A RowSetMemoryOwner object is not defined which is required to retrieve the "
        "string dictionary proxy. Cannot get string ids for column alias \"" +
        column_name + "\".");
  }

  StringDictionaryProxy* sdp(nullptr);
  if (!dict_key.dict_id) {
    sdp = row_set_mem_owner->getLiteralStringDictProxy();
  } else {
    // NOTE: the below call to RowSetMemOwner::getOrAddStringDictProxy is not currently
    // lock protected. Usually this call is done through the
    // Executor::getStringDictionaryProxy() method, which does its own locking before
    // calling RowSetMemOwner::getOrAddStringDictProxy, but we don't have direct acess to
    // an executor at this point, so we are doing our own direct call. However it is not
    // lock protected. If this code should ever be called from multiple threads, we would
    // need to lock this appropriately.
    sdp = row_set_mem_owner->getOrAddStringDictProxy(dict_key, false);
  }

  if (!sdp) {
    throw std::runtime_error("The string dictionary for dictionary (dict_id: " +
                             std::to_string(dict_key.dict_id) +
                             ", db_id: " + std::to_string(dict_key.db_id) +
                             ")"
                             " is undefined. Cannot get string ids for column alias \"" +
                             column_name + "\".");
  }

  return *sdp;
}

}  // namespace

bool RenderQueryRunner::use_parallel_executors_ = false;

RenderQueryRunner::RenderQueryRunner(DBHandler& db_handler,
                                     RenderHandler::Impl& render_handler,
                                     QueryRenderManager& render_manager,
                                     const RenderSessionKey& render_session_key)
    : render_handler_(render_handler)
    , render_manager_(render_manager)
    , render_info_(render_session_key, RenderQueryOptions())
    , render_query_exec_opts_({db_handler.allow_multifrag_,
                               db_handler.allow_loop_joins_,
                               g_enable_watchdog,
                               g_enable_dynamic_watchdog,
                               g_dynamic_watchdog_time_limit,
                               db_handler.system_parameters_.gpu_input_mem_limit,
                               db_handler.jit_debug_}) {}

void RenderQueryRunner::setUseParallelExecutors(const bool use_parallel_executors) {
  use_parallel_executors_ = use_parallel_executors;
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
  CHECK(render_query_type == RenderQuerySpecialtyType::kPolys)
      << "pre-parse of the render-queries are currently only supported for POLYS";

  // TODO(croot):
  // If we do a pre-parse of the query, we don't need to re-gather data, like the
  // referenced tables, during the execution of the query. We should find a way
  // that these parse-steps can be ignored during execution (and re-use the
  // RenderQueryParseData generated here during the execution)
  render_info_.reset(query_opts, heavyai::InSituFlags::kInSitu);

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
  auto query_data_layout =
      getDataLayoutFromRelAlgDag(
          buildRelAlgDagAndClassifyRender(render_info_, getServerRole(), query_ra))
          .second;
  render_timer.query_execution_time_ms += timer_stop(clock_begin);

  // TODO(croot): note that the following is passing the query_data_layout as the
  // ssbo layout when a lines/polys render. Could there ever be a situation where
  // the data from the query for lines/polys could go in the vbo? If so, we need
  // to properly populate the vbo here then too.
  const bool is_notpolyline_render = render_query_type == RenderQuerySpecialtyType::kNone;
  return {
      RenderQueryStructure(render_info_.targets,
                           getReferencedTablesPostQueryRun(render_query_type),
                           render_info_.getInSituFlags()),
      RenderQueryBufferLayouts((is_notpolyline_render ? query_data_layout : nullptr),
                               (is_notpolyline_render ? nullptr : query_data_layout))};
}

namespace {

int64_t get_bigint_from_column(const std::vector<TargetValue>& row,
                               const uint32_t column_idx) {
  CHECK_GE(row.size(), column_idx);
  auto const* scalar_value = boost::get<ScalarTargetValue>(&row[column_idx]);
  CHECK(scalar_value != nullptr);
  auto const* int_value = boost::get<int64_t>(scalar_value);
  CHECK(int_value != nullptr);
  return *int_value;
}

std::pair<RasterMeshMetadata, std::string> validate_raster_mesh2d(
    RenderHandler::Impl& render_handler,
    const std::shared_ptr<const Catalog_Namespace::SessionInfo>& session_info,
    const std::string& raster_query_str,
    const JSONLocation& data_loc) {
  RasterMeshMetadata raster_mesh_metadata;
  const auto format_loc = data_loc.getMember(JSONSchema_v1::Data::kFormatProp);
  CHECK(format_loc.isValid());
  CHECK(format_loc.isObject());

  auto format_type_loc = format_loc.getMember(JSONSchema_v1::Data::kTypeProp);
  CHECK(format_type_loc.isValid());
  CHECK(format_type_loc.isString());

  auto const format_type = to_lower(format_type_loc.getString());

  CHECK(format_type == "raster_mesh2d");

  auto const coords_loc = format_loc.getMember(JSONSchema_v1::Data::kCoordsProp);
  CHECK(coords_loc.isValid());
  CHECK(coords_loc.isObject());

  auto const x_loc = coords_loc.getMember(JSONSchema_v1::Data::kXProp);
  CHECK(x_loc.isValid());
  CHECK(x_loc.isString());
  raster_mesh_metadata.x_coord_name = x_loc.getString();

  auto const y_loc = coords_loc.getMember(JSONSchema_v1::Data::kYProp);
  CHECK(y_loc.isValid());
  CHECK(y_loc.isString());
  raster_mesh_metadata.y_coord_name = y_loc.getString();

  auto const count_star_query =
      "SELECT count(*) as total_count FROM (" + raster_query_str + ")";

  auto const y_dimension_size_query = "SELECT min(total_count), max(total_count) from (" +
                                      count_star_query + " GROUP BY " +
                                      raster_mesh_metadata.x_coord_name + ")";

  auto const x_dimension_size_query = "SELECT min(total_count), max(total_count) from (" +
                                      count_star_query + " GROUP BY " +
                                      raster_mesh_metadata.y_coord_name + ")";

  auto execute_query = [&](auto const& json_loc,
                           auto const& query_string) -> std::shared_ptr<ResultSet> {
    try {
      return render_handler.sqlExecute(session_info, query_string).getRows();
    } catch (const std::exception& e) {
      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
          json_loc,
          "Exception running prequery to determine raster dimensions for query '" +
              raster_query_str + "'. " + e.what()));
    }
  };

  auto count_star_result = execute_query(coords_loc, count_star_query);
  CHECK(count_star_result);
  CHECK_EQ(count_star_result->rowCount(), 1u);
  auto const total_raster_size =
      get_bigint_from_column(count_star_result->getRowAt(0), 0);

  uint32_t raster_size_x{0};
  uint32_t raster_size_y{0};

  if (total_raster_size > 0) {
    auto get_dimension_size_from_query = [&](auto const& json_loc,
                                             auto const& dimension_size_query,
                                             auto const dimension_tag) -> uint32_t {
      auto dimension_size_result = execute_query(json_loc, dimension_size_query);
      CHECK(dimension_size_result);
      CHECK_EQ(dimension_size_result->rowCount(), 1u);
      auto const row = dimension_size_result->getRowAt(0);
      auto const min_dimension_size = get_bigint_from_column(row, 0);
      auto const max_dimension_size = get_bigint_from_column(row, 1);

      RUNTIME_EX_ASSERT(
          min_dimension_size == max_dimension_size,
          "Inalid raster mesh. Result of raster render query '" + raster_query_str +
              "' would not be a planar, rectilinear raster grid. The " + dimension_tag +
              " dimension of the raster is irregular (one scanline in " + dimension_tag +
              " has " + std::to_string(min_dimension_size) + "pixels, another has " +
              std::to_string(max_dimension_size) + " pixels)");

      // TODO(croot): should we put limits on the size of the raster that we can process?
      CHECK_LE(min_dimension_size, std::numeric_limits<uint32_t>::max());

      return static_cast<uint32_t>(min_dimension_size);
    };

    raster_size_x =
        get_dimension_size_from_query(coords_loc, x_dimension_size_query, 'X');
    raster_size_y =
        get_dimension_size_from_query(coords_loc, y_dimension_size_query, 'Y');

    RUNTIME_EX_ASSERT(
        raster_size_x * raster_size_y == total_raster_size,
        "Inalid raster mesh. Result of raster render query '" + raster_query_str +
            "' would not be planar (calculated the resolution of the raster to be " +
            std::to_string(raster_size_x) + "x" + std::to_string(raster_size_y) +
            ", but there are " + std::to_string(total_raster_size) +
            " total pixels resulting from the query)");
  }

  raster_mesh_metadata.dimensions = {raster_size_x, raster_size_y};

  return {raster_mesh_metadata,
          raster_query_str + " ORDER BY " + raster_mesh_metadata.y_coord_name + ", " +
              raster_mesh_metadata.x_coord_name + " ASC"};
}

}  // namespace

RenderQueryExecuteData RenderQueryRunner::executeQuery(
    RenderQueryExecuteTimer& render_timer,
    const std::string& query_str,
    const JSONLocation* data_loc,
    const RenderQueryOptions& query_opts,
    const RenderQuerySpecialtyType render_query_type,
    const heavyai::InSituFlags insitu_flags) {
  // reset any layouts from prior executions
  render_info_.reset(query_opts, insitu_flags);

  auto new_query_str = query_str;
  if (render_query_type == RenderQuerySpecialtyType::kMesh2d) {
    RUNTIME_EX_ASSERT(getServerRole() == ServerRole::kSingle,
                      "Mesh rendering is not supported in distributed");
    CHECK(data_loc);
    std::tie(render_result_processor_metadata_, new_query_str) = validate_raster_mesh2d(
        render_handler_, render_info_.getSessionInfoPtr(), query_str, *data_loc);
  }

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
      new_query_str, render_info_, &query_lock_state);
  render_timer.query_parse_time_ms += timer_stop(clock_begin);

  // NOTE: render allocator only really needs to be initialized for in-situ queries, but
  // we won't know that until after the query is executed. Any hit initializing the
  // allocator for all queries should be negligible.
  // TODO(croot): could look into lazy initialization.
  initRenderAllocator();

  auto render_query_execute_data = executeRenderQueryImpl(
      render_timer,
      query_ra,
      buildRelAlgDagAndClassifyRender(render_info_, getServerRole(), query_ra),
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
    const QueryDataLayout& query_data_layout,
    const std::string& column_name,
    const std::vector<std::string>& column_values_to_convert,
    const ResultSet& results,
    const bool warn) const {
  if (!column_values_to_convert.size()) {
    return {};
  }

  auto const& sdp =
      get_string_dict_proxy_for_column(render_info_.getSessionInfo().getCatalog(),
                                       query_data_layout,
                                       column_name,
                                       results);

  int32_t string_id;
  std::vector<int32_t> string_ids;
  for (const auto& column_value : column_values_to_convert) {
    string_id = sdp.getIdOfStringNoGeneration(column_value);
    if (string_id == StringDictionary::INVALID_STR_ID) {
      const auto error_str = "The string \"" + column_value +
                             "\" does not have a valid id in the dictionary-encoded "
                             "string column aliased by \"" +
                             column_name + "\".";
      if (warn) {
        LOG(WARNING) << error_str;
      } else {
        throw std::runtime_error(error_str);
      }
    }
    string_ids.push_back(string_id);
  }
  return string_ids;
}

std::vector<std::string> RenderQueryRunner::getStringsFromIds(
    const QueryDataLayout& query_data_layout,
    const std::string& column_name,
    const std::vector<int32_t>& column_value_ids,
    const ResultSet& results) const {
  if (!column_value_ids.size()) {
    return {};
  }

  auto const& sdp =
      get_string_dict_proxy_for_column(render_info_.getSessionInfo().getCatalog(),
                                       query_data_layout,
                                       column_name,
                                       results);

  std::vector<std::string> stringvals;
  for (const auto& id : column_value_ids) {
    stringvals.push_back(sdp.getString(id));
  }
  return stringvals;
}

std::unique_ptr<RelAlgDag> RenderQueryRunner::buildRelAlgDagAndClassifyRender(
    RenderInfo& render_info,
    const ServerRole server_role,
    const std::string& query_ra) {
  auto rel_alg_dag = RelAlgDagBuilder::buildDag(query_ra, false);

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
  NonInsituQueryClassifier::classify(
      render_info, *rel_alg_dag, rel_scan_tree.get(), server_role);

  // Alter the RA for render. Do this before any flattening/optimizations are done to
  // the tree.
  RenderRelAlgUtils::alterRAForRender(rel_scan_tree.get(), render_info);

  RelAlgDagBuilder::optimizeDag(*rel_alg_dag);

  return rel_alg_dag;
}

ExecutionResult RenderQueryRunner::validateQuery(
    RenderHandler::Impl& render_handler,
    RenderInfo& render_info,
    std::unique_ptr<RelAlgDag> rel_alg_dag,
    const RenderQueryExecutionOptions& render_query_exec_opts) {
  ExecutionResult result;

  auto timer = DEBUG_TIMER(__func__);

  std::optional<logger::ThreadLocalIds> parent_thread_local_ids;
  auto validate_func = [&](const size_t executor_index) {
    std::optional<logger::LocalIdsScopeGuard> lisg;
    if (parent_thread_local_ids) {
      lisg = parent_thread_local_ids->setNewThreadId();
    }
    auto executor =
        Executor::getExecutor(executor_index,
                              render_handler.db_handler_->jit_debug_ ? "/tmp" : "",
                              render_handler.db_handler_->jit_debug_ ? "mapdquery" : "",
                              render_handler.db_handler_->system_parameters_);
    const auto& session_info = render_info.getSessionInfo();
    const auto [compilation_opts, execution_opts] =
        render_query_exec_opts.convertToRelAlgExecutorOptions(session_info, true);
    result =
        RelAlgExecutor(executor.get(), std::move(rel_alg_dag))
            .executeRelAlgQuery(compilation_opts, execution_opts, false, &render_info);
  };

  if (use_parallel_executors_) {
    parent_thread_local_ids = logger::thread_local_ids();
    auto validate_task = std::make_shared<QueryDispatchQueue::Task>(validate_func);
    render_handler.dispatch_query_task(validate_task);
    auto result_future = validate_task->get_future();
    result_future.get();
  } else {
    validate_func(Executor::UNITARY_EXECUTOR_ID);
  }
  return result;
}

ExecutionResult RenderQueryRunner::executeQuery(
    RenderHandler::Impl& render_handler,
    RenderInfo& render_info,
    std::unique_ptr<RelAlgDag> rel_alg_dag,
    const RenderQueryExecutionOptions& render_query_exec_opts) {
  const auto& session_info = render_info.getSessionInfo();
  CompilationOptions compilation_opts;
  ExecutionOptions execution_opts;
  std::tie(compilation_opts, execution_opts) =
      render_query_exec_opts.convertToRelAlgExecutorOptions(session_info, false);

  if (compilation_opts.device_type == ExecutorDeviceType::CPU &&
      render_info.useCudaBuffers()) {
    render_info.forceNonInSitu();
  }

  auto timer = DEBUG_TIMER(__func__);

  ExecutionResult result;
  std::optional<logger::ThreadLocalIds> parent_thread_local_ids;
  auto query_execute_func = [&](auto const executor_index) {
    std::optional<logger::LocalIdsScopeGuard> lisg;
    if (parent_thread_local_ids) {
      lisg = parent_thread_local_ids->setNewThreadId();
    }
    auto executor =
        Executor::getExecutor(executor_index,
                              render_handler.db_handler_->jit_debug_ ? "/tmp" : "",
                              render_handler.db_handler_->jit_debug_ ? "mapdquery" : "",
                              render_handler.db_handler_->system_parameters_);
    result =
        RelAlgExecutor(executor.get(), std::move(rel_alg_dag))
            .executeRelAlgQuery(compilation_opts, execution_opts, false, &render_info);
  };

  if (use_parallel_executors_) {
    parent_thread_local_ids = logger::thread_local_ids();
    auto query_execute_task =
        std::make_shared<QueryDispatchQueue::Task>(query_execute_func);

    render_handler.dispatch_query_task(query_execute_task);
    auto future = query_execute_task->get_future();
    future.get();
  } else {
    query_execute_func(Executor::UNITARY_EXECUTOR_ID);
  }
  return result;
}

RenderQueryExecuteData RenderQueryRunner::executeRenderQueryImpl(
    RenderQueryExecuteTimer& render_timer,
    const std::string& query_ra,
    std::unique_ptr<RelAlgDag> rel_alg_dag,
    RenderHandler::Impl::QueryLockState&& query_lock_state,
    const JSONLocation* data_loc,
    const RenderQuerySpecialtyType render_query_type) {
  // now run the query
  auto rtnData = executeRenderQuery(render_timer,
                                    std::move(rel_alg_dag),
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
    const RenderQuerySpecialtyType render_query_type) {
  // maintains the list of tables/views used in the query
  SQLSelectedTableContainer sql_selected_tables;

  // builds the list of tables/views and resolves views
  SQLSelectedTablesBuilder table_builder{*this, sql_selected_tables};

  for (const auto& table_name : render_info_.table_names) {
    const auto cat =
        Catalog_Namespace::SysCatalog::instance().getCatalog(table_name.db_name);
    CHECK(cat);
    const auto table_meta = cat->getMetadataForTable(table_name.table_name);
    CHECK(table_meta) << "Cant get metadata for table: \"" << table_name.table_name
                      << "\" in catalog: \"" << table_name.db_name << "\"";
    table_builder.push_back(*cat, *table_meta);
  }

  return sql_selected_tables;
}

std::pair<ExecutionResult, QueryDataLayoutShPtr>
RenderQueryRunner::getDataLayoutFromRelAlgDag(std::unique_ptr<RelAlgDag> rel_alg_dag) {
  auto result = validateQuery(
      render_handler_, render_info_, std::move(rel_alg_dag), render_query_exec_opts_);
  return std::make_pair(
      result,
      std::make_shared<QueryDataLayout>(&render_info_.getSessionInfo().getCatalog(),
                                        render_info_.targets,
                                        QueryDataLayout::LayoutType::INTERLEAVED,
                                        QueryDataLayout::query_sql_type_to_render_type));
}

RenderQueryExecuteData RenderQueryRunner::executeRenderQuery(
    RenderQueryExecuteTimer& render_timer,
    std::unique_ptr<RelAlgDag> rel_alg_dag,
    RenderHandler::Impl::QueryLockState&& query_lock_state,
    const JSONLocation* data_loc,
    const RenderQuerySpecialtyType render_query_type) {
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

  ExecutionResult exe_result;
  SQLSelectedTableContainer sql_selected_tables;
  std::chrono::steady_clock::time_point result_processor_clock;
  {
    // NOTE: locks will be released upon exit of this block
    auto execute_locks = std::move(query_lock_state);

    auto execution_clock = timer_start();
    exe_result = executeQuery(
        render_handler_, render_info_, std::move(rel_alg_dag), render_query_exec_opts_);

    const auto& results = exe_result.getRows();

    // reduce execution time by the time spent during queue waiting
    render_timer.query_execution_time_ms +=
        timer_stop(execution_clock) - results->getQueueTime();
    render_timer.queue_time_ms += results->getQueueTime();

    // start clock for query result processing
    result_processor_clock = timer_start();

    // need to call getReferencedTablesPostQueryRun under execution locks to keep the
    // catalog in-sync with what was used in query execution
    sql_selected_tables = getReferencedTablesPostQueryRun(render_query_type);
  }

  uint64_t num_rows{0};
  if (render_info_.isInSitu()) {
    switch (render_query_type) {
      case RenderQuerySpecialtyType::kPolys: {
        num_rows = RenderResultProcessor::renderGeoInSitu(
            render_manager_,
            RenderResultProcessor::InSituGeoRenderType::kPOLYGONS,
            exe_result,
            session_info,
            data_loc,
            render_info_);
        break;
      }
      case RenderQuerySpecialtyType::kLines: {
        num_rows = RenderResultProcessor::renderGeoInSitu(
            render_manager_,
            RenderResultProcessor::InSituGeoRenderType::kLINES,
            exe_result,
            session_info,
            data_loc,
            render_info_);
        break;
      }
      case RenderQuerySpecialtyType::kNone: {
        num_rows = RenderResultProcessor::renderPointsInSitu(render_info_);
        break;
      }
      case RenderQuerySpecialtyType::kMesh2d: {
        // Unreachable because all mesh2d rendering should be forced non-insitu
        UNREACHABLE();
        break;
      }
    }
  } else {
    // non-in-situ data
    switch (render_query_type) {
      case RenderQuerySpecialtyType::kPolys: {
        num_rows = RenderResultProcessor::renderPolygonsNonInSitu(
            render_manager_, exe_result, session_info, data_loc, render_info_);
        break;
      }
      case RenderQuerySpecialtyType::kLines: {
        num_rows = RenderResultProcessor::renderLinesNonInSitu(
            render_manager_, exe_result, session_info, data_loc, render_info_);
        break;
      }
      case RenderQuerySpecialtyType::kNone: {
        num_rows = RenderResultProcessor::renderPointsNonInSitu(
            exe_result, session_info, data_loc, render_info_);
        break;
      }
      case RenderQuerySpecialtyType::kMesh2d: {
        RUNTIME_EX_ASSERT(getServerRole() == ServerRole::kSingle,
                          "Mesh2d rendering in distributed is not supported");
        CHECK(std::holds_alternative<RasterMeshMetadata>(
            render_result_processor_metadata_));
        num_rows = RenderResultProcessor::processRasterMeshNonInsitu(
            render_manager_,
            exe_result,
            std::get<RasterMeshMetadata>(render_result_processor_metadata_),
            *data_loc,
            render_info_);
        break;
      }
    }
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
