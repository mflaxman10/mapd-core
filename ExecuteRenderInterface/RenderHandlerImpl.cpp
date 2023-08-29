#include "ExecuteRenderInterface/RenderHandlerImpl.h"

#include "ExecuteRenderInterface/RenderQueryUtils/HitTesting/ProjHitTestColSqlBuilder.h"
#include "ExecuteRenderInterface/RenderQueryUtils/RenderQueryRunner.h"
#include "ExecuteRenderInterface/RenderQueryUtils/RenderQueryRunnerAgg.h"
#include "ExecuteRenderInterface/RenderQueryUtils/RenderQueryRunnerLeaf.h"
#include "GfxDriver/Resources/Enums.h"
#include "QueryEngine/ThriftSerializers.h"
#include "QueryRenderer/Enums.h"
#include "QueryRenderer/Interface/ResultCacheTypes.h"
#include "QueryRenderer/PendingRenderClosure.h"
#include "QueryRenderer/QueryRenderManager.h"
#include "QueryRenderer/ThriftUtils.h"
#include "QueryRenderer/Utils/StringUtils.h"
#include "Shared/DbObjectKeys.h"
#include "Shared/Rendering/HitTestTypes.h"
#include "ThriftHandler/DBHandler.h"
#include "gen-cpp/calciteserver_types.h"

namespace {

struct HitTestProjectionQueryInfo {
  std::set<const QueryRenderer::HitTestTableInfo*> table_infos;
  std::vector<std::string> projections;

  // helper function if you know there is just one table info
  const QueryRenderer::HitTestTableInfo& getSingleTableInfo() const {
    CHECK_EQ(table_infos.size(), 1u);
    return *(*table_infos.begin());
  }
};

std::string build_hittest_projection_query(const HitTestProjectionQueryInfo& info) {
  // gather these
  std::vector<std::string> table_names;
  std::vector<std::string> rowid_filters;

  // iterate the data
  for (auto const* ti : info.table_infos) {
    // get the table info and key
    CHECK(ti);
    auto const& table_key = ti->getTableKeyRef();

    // get and validate the table descriptor
    auto const catalog =
        Catalog_Namespace::SysCatalog::instance().getCatalog(table_key.db_id);
    CHECK(catalog);
    auto const* td = catalog->getMetadataForTable(table_key.table_id);
    CHECK(td) << "Table doesn't exist for " << table_key;

    // append table name
    table_names.push_back(catalog->name() + "." + td->tableName);

    // append rowid filter
    auto const& rowid_map = ti->col_rowid_map;
    CHECK_EQ(rowid_map.size(), 1u);
    auto const value = rowid_map.begin()->second;
    rowid_filters.push_back(catalog->name() + "." + td->tableName +
                            ".rowid = " + std::to_string(value));
  }

  // concat the lists
  auto const all_tables = boost::algorithm::join(table_names, ", ");
  auto const all_rowid_filters = boost::algorithm::join(rowid_filters, " AND ");
  auto const all_projections = boost::algorithm::join(info.projections, ", ");

  // assemble query string
  // TODO(croot): what about non-projection queries?
  // TODO(croot): what about poly tables?
  return "SELECT " + all_projections + " FROM " + all_tables + " WHERE " +
         all_rowid_filters;
}

#ifdef MAPD_EDITION_EE

void convert_raw_pixel_data(TRawPixelData& thrift_raw_pixel_data,
                            const QueryRenderer::RawRenderData& raw_render_data) {
  thrift_raw_pixel_data.width = raw_render_data.width;
  thrift_raw_pixel_data.height = raw_render_data.height;
  for (auto& passItr : raw_render_data.raw_pass_data) {
    TRawRenderPassDataResult thrift_pass_data;
    thrift_pass_data.num_pixel_channels = passItr.second.num_pixel_channels;
    thrift_pass_data.num_pixel_samples = passItr.second.num_pixel_samples;

    thrift_pass_data.pixels =
        std::string((char*)&passItr.second.pixels[0],
                    passItr.second.pixels.size() *
                        sizeof(decltype(passItr.second.pixels)::value_type));
    thrift_pass_data.row_ids_A =
        std::string((char*)&passItr.second.rowids_a[0],
                    passItr.second.rowids_a.size() *
                        sizeof(decltype(passItr.second.rowids_a)::value_type));
    thrift_pass_data.row_ids_B =
        std::string((char*)&passItr.second.rowids_b[0],
                    passItr.second.rowids_b.size() *
                        sizeof(decltype(passItr.second.rowids_b)::value_type));
    thrift_pass_data.table_ids =
        std::string((char*)&passItr.second.table_ids[0],
                    passItr.second.table_ids.size() *
                        sizeof(decltype(passItr.second.table_ids)::value_type));
    thrift_pass_data.accum_data =
        std::string((char*)&passItr.second.accum_data[0],
                    passItr.second.accum_data.size() *
                        sizeof(decltype(passItr.second.accum_data)::value_type));
    thrift_pass_data.accum_depth = passItr.second.accum_depth;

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

}  // namespace

RenderHandler::Impl::Impl(DBHandler* db_handler,
                          const size_t render_mem_bytes,
                          const size_t max_concurrent_render_sessions,
                          const bool compositor_use_last_gpu,
                          const bool enable_auto_clear_render_mem,
                          const int render_oom_retry_threshold,
                          const bool renderer_prefer_igpu,
                          const uint32_t renderer_vulkan_timeout_ms,
                          const bool renderer_use_parallel_executors,
                          const SystemParameters system_parameters,
                          const bool renderer_enable_slab_allocation)
    : db_handler_(db_handler)
    , enable_auto_clear_render_mem_(enable_auto_clear_render_mem)
    , render_oom_retry_threshold_(render_oom_retry_threshold)
    , system_parameters_(system_parameters) {
  CHECK(db_handler_);
  ::QueryRenderer::RenderQueryRunner::setUseParallelExecutors(
      renderer_use_parallel_executors);
  auto server_role = db_handler->leaf_aggregator_.leafCount() > 0
                         ? QueryRenderer::ServerRole::kAggregator
                         : (g_cluster ? QueryRenderer::ServerRole::kLeaf
                                      : QueryRenderer::ServerRole::kSingle);
  render_manager_ = std::make_unique<::QueryRenderer::QueryRenderManager>(
      db_handler_->data_mgr_.get(),
      renderer_prefer_igpu,
      server_role,
      render_mem_bytes,
      max_concurrent_render_sessions,
      renderer_vulkan_timeout_ms,
      compositor_use_last_gpu,
      gfx::RasterSampleCount::k4,
      renderer_enable_slab_allocation);
}

RenderHandler::Impl::~Impl() {}

void RenderHandler::Impl::disconnect(const TSessionId& session) {
  std::lock_guard<std::mutex> render_lock(render_mutex_);
  render_manager_->removeSessionId(session);
}

void RenderHandler::Impl::render_vega(
    TRenderResult& _return,
    const std::shared_ptr<Catalog_Namespace::SessionInfo> session_info,
    const int64_t widget_id,
    std::string&& vega_json,
    const int32_t compression_level,
    const std::string& nonce) {
  _return.execution_time_ms = 0;
  _return.render_time_ms = 0;
  _return.nonce = nonce;

  QueryRenderer::PngData::validateCompressionLevel(compression_level);

  QueryRenderer::RenderRequestInfo render_request_info;

  ScopeGuard log_at_exit = [&_return, &nonce] {
    LOG(INFO) << "render_vega-COMPLETED nonce:" << nonce
              << " Total Execution: " << _return.execution_time_ms
              << " (ms), Total Render: " << _return.render_time_ms << " (ms)";
  };

  {
    // take render lock
    std::lock_guard<std::mutex> render_lock(render_mutex_);

    LOG(INFO) << "render_vega :" << *session_info << ":widget_id:" << widget_id
              << ":compression_level:" << compression_level << ":vega_json:" << vega_json
              << ":nonce:" << nonce;

    CHECK(session_info);
    auto& leaf_aggregator = db_handler_->leaf_aggregator_;

    auto vega = std::move(vega_json);
    const QueryRenderer::RenderSession* render_session{nullptr};

    render_request_info = check_oom_w_retry(*this, [&](const size_t retry_cnt) {
      render_session = &render_manager_->getOrCreateRenderSession(
          session_info, widget_id, std::move(vega));

      CHECK(render_session);

      try {
        if (leaf_aggregator.leafCount() > 0) {
          // @TODO distributed broken!
#ifdef MAPD_EDITION_EE
          return leaf_aggregator.render(
              nonce,
              render_manager_.get(),
              *render_session,
              std::make_unique<QueryRenderer::RenderQueryRunnerAgg>(
                  *db_handler_, *this, *render_manager_, render_session->getKey()));
#else
        throw_distributed_render_disabled();
#endif  // MAPD_EDITION_EE
        } else {
          return render_manager_->runRenderRequest(
              *render_session,
              std::make_unique<QueryRenderer::RenderQueryRunner>(
                  *db_handler_, *this, *render_manager_, render_session->getKey()));
        }
      } catch (...) {
        // intentional copy of the vega in the case the render_session is cleared out
        // during a retry
        vega = render_session->getVegaJSON();
        std::rethrow_exception(std::current_exception());
      }
    });

    _return.vega_metadata = render_session->getRenderContext().serializeToVega();
  }  // release render lock

  // now do the PNG encoding
  // any renderData that gets to here must be a RenderPixels
  // Thrift is now free to call render_vega again from a different thread
  // @TODO(se) do the un-multiply here too?
  auto png_timer = timer_start();
  auto const* pixels =
      boost::get<QueryRenderer::RenderPixels>(&render_request_info.renderData);
  RUNTIME_EX_ASSERT(pixels, "Unable to encode PNG, pixels is NULL");
  _return.image =
      QueryRenderer::QueryRenderManager::encodePNG(*pixels, compression_level);
  auto png_time_ms = timer_stop(png_timer);

  _return.execution_time_ms = render_request_info.total_execution_time_ms;
  _return.render_time_ms = render_request_info.total_render_time_ms + png_time_ms;
}

void RenderHandler::Impl::start_render_query(TPendingRenderQuery& _return,
                                             const TSessionId& session,
                                             const int64_t widget_id,
                                             const int16_t node_idx,
                                             std::string&& vega_json) {
#ifdef MAPD_EDITION_EE
  if (db_handler_->leaf_aggregator_.leafCount() > 0) {
    throw std::runtime_error("start_render_query() can only be called on leaf nodes.");
  }

#ifndef HAVE_CUDA
  throw std::runtime_error(
      "Backend rendering in Distributed CPU-only mode is currently unsupported.");
#endif

  auto session_copy = db_handler_->get_session_copy(session);
  const auto session_ptr = std::make_shared<Catalog_Namespace::SessionInfo>(session_copy);

  auto const& render_session = render_manager_->getOrCreateRenderSession(
      session_ptr, widget_id, std::move(vega_json));

  // TODO(croot): do we need to lock the render_mutex_ here?
  start_render_query_impl_(_return, render_session, node_idx);
#else
  throw_distributed_render_disabled();
#endif  // MAPD_EDITION_EE
}

void RenderHandler::Impl::start_render_query_impl_(
    TPendingRenderQuery& _return,
    const ::QueryRenderer::RenderSession& render_session,
    const int16_t node_idx,
    const int64_t requested_render_id) {
  auto closure = ::QueryRenderer::PendingRenderClosure::create(
      node_idx,
      render_session,
      std::make_unique<QueryRenderer::RenderQueryRunnerLeaf>(
          *db_handler_, *this, *render_manager_, render_session.getKey()),
      render_manager_.get(),
      requested_render_id);
  _return.id = closure->getId();
}

void RenderHandler::Impl::execute_next_render_step(
    TRenderStepResult& _return,
    const TPendingRenderQuery& pending_render,
    const TRenderAggDataMap& merged_data) {
#ifdef MAPD_EDITION_EE
  if (db_handler_->leaf_aggregator_.leafCount() > 0) {
    throw std::runtime_error(
        "render_vega_raw_pixels() can only be called on leaf nodes.");
  }

  auto merged_agg_data = ::QueryRenderer::convertThriftAggDataMap(merged_data);

  auto const& prev_closure =
      ::QueryRenderer::PendingRenderClosure::getClosureById(pending_render.id);
  auto const node_idx = prev_closure.getNodeIdx();
  auto const& render_session = prev_closure.getRenderSession();

  auto step_result =
      check_oom_w_retry(*this, [&](const size_t retry_cnt) -> decltype(auto) {
        if (retry_cnt > 0) {
          // Doing a retry, which means the previous render closure should've been
          // removed. We'll need to start the render from scratch, so re-start the pending
          // render closure here, reusing the old id.
          VLOG(1) << "Retrying render (retry count = " << retry_cnt << ")";
          CHECK(!::QueryRenderer::PendingRenderClosure::hasClosureById(pending_render.id))
              << pending_render.id;
          TPendingRenderQuery pending_render_restart;
          start_render_query_impl_(
              pending_render_restart, render_session, node_idx, pending_render.id);
          CHECK_EQ(pending_render_restart.id, pending_render.id);
        }
        return ::QueryRenderer::PendingRenderClosure::executeNextStep(pending_render.id,
                                                                      merged_agg_data);
      });

  if (!step_result.finished()) {
    CHECK(boost::get<QueryRenderer::RawRenderData>(
              step_result.render_request_info.renderData)
              .isEmpty());
    const auto map_byte_sz =
        convertAggDataMapForThrift(_return.merge_data, step_result.merge_data);
    if (map_byte_sz) {
      if (map_byte_sz > DBHandler::max_bytes_for_thrift()) {
        throw std::runtime_error(
            "Render aggregator data map is too big to transfer to aggregator. Data "
            "size: " +
            std::to_string(map_byte_sz) + " bytes. Max size: " +
            std::to_string(DBHandler::max_bytes_for_thrift()) + " bytes.");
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
}

std::string RenderHandler::Impl::dump_table_col_names(
    const VegaTableColNamesMap& table_col_names) {
  std::ostringstream oss;
  for (const auto& table_col : table_col_names) {
    oss << ":" << table_col.first;
    for (const auto& col : table_col.second) {
      oss << "," << col;
    }
  }
  return oss.str();
}

void RenderHandler::Impl::get_result_row_for_pixel(
    TPixelTableRowResult& _return,
    const std::shared_ptr<Catalog_Namespace::SessionInfo> session_info,
    const int64_t widget_id,
    const TPixel& pixel,
    const VegaTableColNamesMap& table_col_names,
    const bool column_format,
    const int32_t pixel_radius,
    const std::string& nonce) {
  _return.nonce = nonce;
  std::lock_guard<std::mutex> render_lock(render_mutex_);
  CHECK(session_info);

  LOG(INFO) << "get_result_row_for_pixel :" << *session_info << ":widget_id:" << widget_id
            << ":pixel.x:" << pixel.x << ":pixel.y:" << pixel.y
            << ":column_format:" << column_format << ":pixel_radius:" << pixel_radius
            << ":table_col_names" << dump_table_col_names(table_col_names)
            << ":nonce:" << nonce;

  int64_t total_time = 0;
  ScopeGuard log_at_exit = [&total_time, &nonce] {
    LOG(INFO) << "get_result_row_for_pixel-COMPLETED nonce:" << nonce
              << ", Execute Time: " << total_time << " (ms)";
  };

  total_time = measure<>::execution([&]() {
    CHECK(render_manager_);

    _return.pixel = pixel;

    if (!render_manager_->hasRenderSession(
            QueryRenderer::RenderSessionKey(session_info, widget_id))) {
      _return.table_id = {-1};
      _return.row_id = {-1};
      _return.vega_table_name = "";
      return;
    }

    // render session known to exist
    auto const& render_session =
        render_manager_->getOrCreateRenderSession(session_info, widget_id, "");

    QueryRenderer::ResultCacheId cache_id;
    int64_t row_id;
    std::string vega_table_name;
    int16_t node_idx;
    std::tie(cache_id, row_id, vega_table_name, node_idx) =
        render_manager_->getIdAt(render_session, pixel.x, pixel.y, pixel_radius);

    _return.vega_table_name = vega_table_name;
    _return.table_id = {cache_id};
    _return.row_id = {row_id};

    // NOTE: 0 for cache_id or -1 for row_id indicates nothing was hit
    if (cache_id != 0 && row_id >= 0) {
      TQueryResult ret;
      ret.row_set.is_columnar = column_format;

      auto& leaf_aggregator = db_handler_->leaf_aggregator_;
      CHECK_GT(cache_id, 0u);  // must be valid ResultSetCache cache_id

      if (leaf_aggregator.leafCount() > 0 &&
          node_idx != ::QueryRenderer::QueryRenderManager::kAggregatorNodeIndex) {
#ifdef MAPD_EDITION_EE
        // We've hit a pixel that was rendered by a leaf, so redistribute the hit-test
        // to that leaf
        _return = leaf_aggregator.getResultRowForPixelOnLeaf(render_session.getKey(),
                                                             pixel,
                                                             table_col_names,
                                                             column_format,
                                                             pixel_radius,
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
                                                           0,
                                                           0),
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
            cache_id, row_id /*, ResultSet::GeoReturnType::WktString*/);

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

        // match "* AS x"
        static std::regex projectAsRegex(
            R"(^\s*[\S\s]+\s+as\s+(\w+)\s*$)",
            std::regex_constants::ECMAScript | std::regex_constants::icase);

        std::smatch projectAsMatch;

        size_t i;
        TRow trow;

        auto const num_queries = itr->second.size();
        std::vector<HitTestProjectionQueryInfo> hit_test_projection_query_infos(
            num_queries);

        // iterate through the columns requested by the user, and look for
        // it in the generated results (results are either cached or generated
        // by the above query)
        // If the particular column is not found, then keep those as we'll
        // run a final query to get those columns for a specific rowid of
        // the original table
        for (size_t idx = 0; idx < num_queries; ++idx) {
          std::string colName = itr->second[idx];

          // check for colName being a projection "something AS x"
          // and replace with just the "x"
          if (std::regex_match(colName, projectAsMatch, projectAsRegex)) {
            colName = projectAsMatch[1];
          }

          // iterate through results to see if we've already generated results
          // for this particular column.
          const Analyzer::ColumnVar* col_var = nullptr;
          Analyzer::Expr* target_expr = nullptr;
          bool colvar_references_multiple_tables = false;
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
                target_expr = target->get_expr();
                CHECK(target_expr) << "No expr for target: " << target->toString();
                std::set<const Analyzer::ColumnVar*,
                         bool (*)(const Analyzer::ColumnVar*, const Analyzer::ColumnVar*)>
                    colvar_set(Analyzer::ColumnVar::colvar_comp);
                target_expr->collect_column_var(colvar_set, false);
                if (!colvar_set.empty()) {
                  col_var = *(colvar_set.begin());
                  const auto table_key = col_var->getTableKey();
                  if (static_cast<size_t>(
                          std::count_if(colvar_set.begin(),
                                        colvar_set.end(),
                                        [&table_key](const auto col_var_ptr) {
                                          return col_var_ptr->getTableKey() == table_key;
                                        })) != colvar_set.size()) {
                    colvar_references_multiple_tables = true;
                  }
                }
              }
              break;
            }
          }

          //
          // limited handling of colvar-references-multiple-tables case
          //

          if (colvar_references_multiple_tables) {
            // must be a projection query
            // we already know it doesn't have rows
            // doesn't matter if a project-as or not, as we're gonna rebuild the SQL
            // anyway
            if (is_projection_query) {
              // we still have the target expression
              CHECK(target_expr);
              // fetch the colvar set again
              std::set<const Analyzer::ColumnVar*,
                       bool (*)(const Analyzer::ColumnVar*, const Analyzer::ColumnVar*)>
                  colvar_set(Analyzer::ColumnVar::colvar_comp);
              target_expr->collect_column_var(colvar_set, false);
              // we know it's not empty, from before
              CHECK(!colvar_set.empty());
              for (auto const* cv : colvar_set) {
                // get table info for this colvar
                auto& all_table_by_key =
                    all_table_info.get<::QueryRenderer::HitTestTableInfo::KeyTag>();
                auto table_itr = all_table_by_key.find(cv->getTableKey());
                CHECK(table_itr != all_table_by_key.end());
                auto const* ti = &(*table_itr);
                CHECK(ti);

                // add it as a table to be projected from in this query
                hit_test_projection_query_infos[idx].table_infos.emplace(ti);
              }

              // build SQL for the target expression
              QueryRenderer::ProjHitTestColSqlBuilder sql_builder(*target_expr, colName);
              auto const sql = sql_builder.build();
              hit_test_projection_query_infos[idx].projections.push_back(sql);

              // skip to next column (idx loop)
              continue;
            } else {
              // error as before
              throw std::runtime_error(
                  "Column \"" + colName + "\" from the query \"" + query_str +
                  "\" references columns from separate tables. Hit-testing columns of "
                  "this type is not currently supported (not a projection query)");
            }
          }

          if (has_rows && i != result_targets.size()) {
            // Found the colum in the generated results, so convert it
            // into the return format expected

            if (ret.row_set.row_desc.empty()) {
              ret.row_set.row_desc.resize(num_queries);
            }
            const auto& target_entry = *result_targets[i];
            const auto expr = target_entry.get_expr();
            CHECK(expr) << "Invalid target entry " << target_entry.get_resname()
                        << " at idx " << i;
            const auto& type_info = expr->get_type_info();
            ret.row_set.row_desc[idx] = ThriftSerializers::target_meta_info_to_thrift(
                TargetMetaInfo(target_entry.get_resname(), type_info), idx);

            if (column_format) {
              if (ret.row_set.columns.empty()) {
                ret.row_set.columns.resize(num_queries);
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
              db_handler_->value_to_thrift_column(crt_row[i], type_info, tcol);
              ret.row_set.columns[idx] = tcol;
            } else {
              if (trow.cols.empty()) {
                trow.cols.resize(num_queries);
              }
              const auto crt_row = result_row_ptr->getRowAt(row_id);
              if (crt_row.empty()) {
                throw std::runtime_error(
                    "get_result_row_for_pixel(): invalid result entry id " +
                    std::to_string(row_id) + " for query \"" + query_str +
                    "\" at pixel [" + std::to_string(pixel.x) + ", " +
                    std::to_string(pixel.y) + "].");
              }
              trow.cols[idx] = db_handler_->value_to_thrift(crt_row[i], type_info);
            }
          } else if (is_projection_query) {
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
              auto& all_table_by_key =
                  all_table_info.get<::QueryRenderer::HitTestTableInfo::KeyTag>();
              auto table_itr = all_table_by_key.find(col_var->getTableKey());
              if (table_itr != all_table_by_key.end()) {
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
              QueryRenderer::ProjHitTestColSqlBuilder sql_builder(*expr, colName);
              hit_test_projection_query_infos[idx].table_infos.emplace(table_ptr_to_use);
              hit_test_projection_query_infos[idx].projections.push_back(
                  sql_builder.build());
            } else {
              if (projectAsMatch.empty()) {
                // TODO(croot): this does not handle the case where the user is
                // requesting a column that exists in multiple tables from the query. To
                // resolve this arbitrary column, the user would need to supply the
                // column like this: <table>.<column>, but this is not supported yet.
                auto table_itr = std::find_if(all_table_info.begin(),
                                              all_table_info.end(),
                                              [&colName](const auto table_info_ptr) {
                                                return table_info_ptr.hasColumn(colName);
                                              });

                if (table_itr == all_table_info.end()) {
                  throw std::runtime_error(
                      "Cannot find the column " + colName +
                      " in any of the hit-test tables from query \"" + query_str + "\".");
                }
                table_ptr_to_use = &(*table_itr);
              }
              hit_test_projection_query_infos[idx].table_infos.emplace(table_ptr_to_use);
              hit_test_projection_query_infos[idx].projections.push_back(
                  itr->second[idx]);
            }
          } else {
            throw std::runtime_error("Cannot find column " + colName +
                                     " in hit-test cache for query \"" + query_str +
                                     "\".");
          }
        }

        // Run a final query to generate results of the columns that weren't found
        // in the original render query.
        // Requires a rowid column of a reference-able table for backreferencing.
        if (is_projection_query) {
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

          for (size_t idx = 0; idx < num_queries; ++idx) {
            auto const& info = hit_test_projection_query_infos[idx];
            if (info.table_infos.size() == 0u) {
              // no source tables gathered for this query, leave output slot empty
              continue;
            }

            std::string hittest_query_str;
            if (has_rows) {
              // extract what must be a single info
              auto const& hittest_table_info = info.getSingleTableInfo();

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
                auto owning_col_name =
                    hittest_table_info.table_info.getOwningColName(*rowid_item.first);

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
                  CHECK(int_val) << "\"" + col_rowid_itr->first + "\" must be an integer";

                  col_rowid_map_copy[col_rowid_itr->first] = *int_val;
                }
              }

              // all rowid columns must be accounted for
              if (col_rowid_map_copy.size() != hittest_table_info.col_rowid_map.size()) {
                const auto& table_name = hittest_table_info.getTableNameRef();
                throw std::runtime_error(
                    "Not all rowid columns are accounted for when hit-testing query "
                    "\"" +
                    query_str + "\". " +
                    std::to_string(hittest_table_info.col_rowid_map.size()) +
                    " rowid columns expected, but found " +
                    std::to_string(col_rowid_map_copy.size()) +
                    " rowid columns in the result for table \"" + table_name.table_name +
                    "\" in catalog \"" + table_name.db_name + "\".");
              }

              // make a copy of info but with the replacement col_rowid_map
              QueryRenderer::HitTestTableInfo hittest_table_info_copy{hittest_table_info};
              hittest_table_info_copy.col_rowid_map = col_rowid_map_copy;
              HitTestProjectionQueryInfo info_copy{{&hittest_table_info_copy},
                                                   info.projections};

              hittest_query_str = build_hittest_projection_query(info_copy);
            } else {
              hittest_query_str = build_hittest_projection_query(info);
            }

            ExecutionResult tmp_exec_result;
            lockmgr::LockedTableDescriptors locks;
            auto query_state =
                db_handler_->create_query_state(session_info, hittest_query_str);
            db_handler_->sql_execute_impl(tmp_exec_result,
                                          query_state->createQueryStateProxy(),
                                          column_format,
                                          ExecutorDeviceType::CPU,
                                          -1,
                                          -1,
                                          /*uses_calcite=*/true,
                                          locks);
            TQueryResult tmp_result;
            DBHandler::convertData(tmp_result,
                                   tmp_exec_result,
                                   query_state->createQueryStateProxy(),
                                   column_format,
                                   -1,
                                   -1);

            // build out the results of from the hit-test query, placed in the
            // appropriate slot index
            auto const num_projections = info.projections.size();
            CHECK_EQ(tmp_result.row_set.row_desc.size(), num_projections);
            CHECK(column_format || tmp_result.row_set.rows.size() == 1)
                << "column_format: " << column_format
                << ", row size: " << tmp_result.row_set.rows.size();

            if (ret.row_set.row_desc.empty()) {
              ret.row_set.row_desc.resize(num_queries);
            }
            for (i = 0; i < num_projections; ++i) {
              ret.row_set.row_desc[idx] = tmp_result.row_set.row_desc[i];

              if (column_format) {
                if (ret.row_set.columns.empty()) {
                  ret.row_set.columns.resize(num_queries);
                }
                ret.row_set.columns[idx] = tmp_result.row_set.columns[i];
              } else {
                // NOTE: already checked that the number of rows in tmp result is 1
                CHECK(!trow.cols.empty());
                trow.cols[idx] = tmp_result.row_set.rows[0].cols[i];
              }
            }
          }
        }

        if (!trow.cols.empty()) {
          ret.row_set.rows.push_back(trow);
        }
        _return.row_set = ret.row_set;
      }
    }
  });
}

void RenderHandler::Impl::clear_gpu_memory() {
  std::lock_guard<std::mutex> render_lock(render_mutex_);
  clear_gpu_memory_impl();
}

void RenderHandler::Impl::clear_gpu_memory_impl() {
  CHECK(render_manager_);
  LOG(INFO) << "clearing render context/memory on gpus "
            << QueryRenderer::to_string(render_manager_->getAllGpuIds());
  render_manager_->clearGpuMemory();
}

void RenderHandler::Impl::clear_cpu_memory() {
  std::lock_guard<std::mutex> render_lock(render_mutex_);
  CHECK(render_manager_);
  render_manager_->clearCpuMemory();
}

std::string RenderHandler::Impl::get_renderer_status_json() const {
  CHECK(render_manager_);
  return render_manager_->getRendererStatusJSON();
}

bool RenderHandler::Impl::validate_renderer_status_json(
    const std::string& other_renderer_status_json) const {
  CHECK(render_manager_);
  return render_manager_->validateRendererStatusJSON(other_renderer_status_json);
}

void RenderHandler::Impl::shutdown() {
  render_manager_.reset();
}

RenderHandler::Impl::QueryLockState::QueryLockState()
    : execute_read_lock_(*legacylockmgr::LockMgr<std::shared_mutex, bool>::getMutex(
          legacylockmgr::ExecutorOuterLock,
          true)) {}

void RenderHandler::Impl::QueryLockState::takeOwnershipOfTableLocks(
    lockmgr::LockedTableDescriptors&& table_descriptor_locks) {
  CHECK(execute_read_lock_ && execute_read_lock_.owns_lock())
      << "Execute read lock needs to be acquired first before table descriptor locks";
  CHECK_EQ(table_descriptor_locks_.size(), 0ul);
  table_descriptor_locks_ = std::move(table_descriptor_locks);
}

std::string RenderHandler::Impl::parseToRelAlgAndAcquireLocks(
    const std::string& query_str,
    RenderInfo& render_info,
    QueryLockState* query_lock_state) {
  auto query_state =
      db_handler_->create_query_state(render_info.getSessionInfoPtr(), query_str);

  const bool acquire_locks = query_lock_state != nullptr;
  auto [thrift_plan_result, locks] =
      db_handler_->parse_to_ra(query_state->createQueryStateProxy(),
                               query_str,
                               {},
                               acquire_locks,
                               system_parameters_);

  // grabs all the selected-from tables, even views. This is used by the renderer to
  // resolve view hit-testing.
  // NOTE: the same table name could exist in both the primary and resolved tables.

  auto& primary_tables = thrift_plan_result.primary_accessed_objects.tables_selected_from;
  for (auto& name : primary_tables) {
    render_info.table_names.emplace(name[1], name[0]);
  }
  auto& resolved_tables =
      thrift_plan_result.resolved_accessed_objects.tables_selected_from;
  for (auto& name : resolved_tables) {
    render_info.table_names.emplace(name[1], name[0]);
  }

  if (query_lock_state) {
    query_lock_state->takeOwnershipOfTableLocks(std::move(locks));
  }
  return thrift_plan_result.plan_result;
}

ExecutionResult RenderHandler::Impl::sqlExecute(
    const std::shared_ptr<const Catalog_Namespace::SessionInfo>& session_info,
    const std::string& sql_query_str) {
  ExecutionResult exec_result;
  lockmgr::LockedTableDescriptors locks;
  auto query_state = db_handler_->create_query_state(session_info, sql_query_str);
  db_handler_->sql_execute_impl(exec_result,
                                query_state->createQueryStateProxy(),
                                /*column_format=*/true,
                                session_info->get_executor_device_type(),
                                -1,
                                -1,
                                /*uses_calcite=*/true,
                                locks);
  return exec_result;
}

void RenderHandler::Impl::dispatch_query_task(
    std::shared_ptr<QueryDispatchQueue::Task> query_task) {
  return db_handler_->dispatch_query_task(std::move(query_task), false);
}
