#include "ThriftHandler/MapDRenderHandler.h"

#ifdef HAVE_RENDERING
#include "ExecuteRenderInterface/MapDRenderHandlerImpl.h"
#else
class MapDRenderHandler::Impl {};
#endif  // HAVE_RENDERING

namespace {
#ifndef HAVE_RENDERING
void throw_render_disabled() {
  throw std::runtime_error("Backend rendering is disabled.");
}
#endif  // HAVE_RENDERING
}  // namespace

MapDRenderHandler::MapDRenderHandler(MapDHandler* mapd_handler,
                                     const size_t render_mem_bytes,
                                     const size_t render_poly_cache_bytes,
                                     const size_t max_concurrent_render_sessions,
                                     const bool enable_auto_clear_render_mem,
                                     const int render_oom_retry_threshold,
                                     const SystemParameters mapd_parameters)
#ifdef HAVE_RENDERING
    : impl_(std::make_unique<Impl>(mapd_handler,
                                   render_mem_bytes,
                                   render_poly_cache_bytes,
                                   max_concurrent_render_sessions,
                                   enable_auto_clear_render_mem,
                                   render_oom_retry_threshold,
                                   mapd_parameters)) {
}
#else
{
}
#endif  // HAVE_RENDERING

MapDRenderHandler::~MapDRenderHandler() = default;

void MapDRenderHandler::disconnect(const TSessionId& session) {
#ifdef HAVE_RENDERING
  impl_->disconnect(session);
#else
  throw_render_disabled();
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
  impl_->render_vega(
      _return, session_info, widget_id, vega_json, compression_level, nonce);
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
  impl_->start_render_query(_return, session, widget_id, node_idx, vega_json);
#else
  throw_render_disabled();
#endif  // HAVE_RENDERING
}

void MapDRenderHandler::execute_next_render_step(
    TRenderStepResult& _return,
    const TPendingRenderQuery& pending_render,
    const TRenderAggDataMap& merged_data) {
#ifdef HAVE_RENDERING
  impl_->execute_next_render_step(_return, pending_render, merged_data);
#else
  throw_render_disabled();
#endif  // HAVE_RENDERING
}

void MapDRenderHandler::get_result_row_for_pixel(
    TPixelTableRowResult& _return,
    const std::shared_ptr<Catalog_Namespace::SessionInfo> session_info,
    const int64_t widget_id,
    const TPixel& pixel,
    const std::map<std::string, std::vector<std::string>>& table_col_names,
    const bool column_format,
    const int32_t pixelRadius,
    const std::string& nonce) {
#ifdef HAVE_RENDERING
  impl_->get_result_row_for_pixel(_return,
                                  session_info,
                                  widget_id,
                                  pixel,
                                  table_col_names,
                                  column_format,
                                  pixelRadius,
                                  nonce);
#else
  throw_render_disabled();
#endif  // HAVE_RENDERING
}

void MapDRenderHandler::clear_gpu_memory() {
#ifdef HAVE_RENDERING
  impl_->clear_gpu_memory();
#else
  throw_render_disabled();
#endif  // HAVE_RENDERING
}

void MapDRenderHandler::clear_cpu_memory() {
#ifdef HAVE_RENDERING
  impl_->clear_cpu_memory();
#else
  throw_render_disabled();
#endif  // HAVE_RENDERING
}

QueryRenderer::QueryRenderManager* MapDRenderHandler::get_render_manager() {
#ifdef HAVE_RENDERING
  return impl_->get_render_manager();
#else
  throw_render_disabled();
  return nullptr;
#endif  // HAVE_RENDERING
}

void MapDRenderHandler::handle_ddl(Parser::DDLStmt* ddl) {
#ifdef HAVE_RENDERING
  impl_->handle_ddl(ddl);
#else
  throw_render_disabled();
#endif  // HAVE_RENDERING
}

void MapDRenderHandler::shutdown() {
#ifdef HAVE_RENDERING
  impl_->shutdown();
#else
  throw_render_disabled();
#endif  // HAVE_RENDERING
}
