/*
 * Copyright 2017 MapD Technologies, Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/*
 * File:   MapDRenderHandler.h
 * Author: Chris Root
 *
 * Created on Nov 6, 2017, 10:00 AM
 */

#ifndef MAPDRENDERHANDLER_H_
#define MAPDRENDERHANDLER_H_

#include <exception>
#include "../MapDHandler.h"
#include "Shared/MapDParameters.h"

namespace QueryRenderer {
struct SQLSelectedTablesBuilder;
}  // namespace QueryRenderer

class MapDRenderHandler {
 public:
  ~MapDRenderHandler();

#ifdef HAVE_RENDERING
  template <class UnaryFunction>
  static decltype(auto) check_oom(MapDRenderHandler& render_handler, UnaryFunction f) {
    try {
      return f();
    } catch (GfxDriver::OutOfGpuMemoryError& e) {
      if (render_handler.enable_auto_clear_render_mem_) {
        // auto clear gpu memory - assumes lock is acquired on the
        // QueryRenderManager::_renderMtx mutex
        LOG(INFO) << "Caught an out-of-gpu-memory error in the renderer. The gpu memory "
                     "consumed by the renderer will be purged.";
        render_handler.clear_gpu_memory_impl();
      }
      std::rethrow_exception(std::current_exception());
    }
  }

  template <class UnaryFunction>
  static decltype(auto) check_oom_w_retry(MapDRenderHandler& render_handler,
                                          UnaryFunction f) {
    size_t retry_cnt{0};
    auto call_f_w_retry_cnt = [&]() -> decltype(auto) { return f(retry_cnt++); };

    auto timer = timer_start();
    try {
      return check_oom(render_handler, call_f_w_retry_cnt);
    } catch (GfxDriver::OutOfGpuMemoryError& e) {
      if (render_handler.enable_auto_clear_render_mem_) {
        // do a single retry if the query took less than configured threshold (in ms)
        auto time_ms = timer_stop(timer);
        if (time_ms < render_handler.render_oom_retry_threshold_) {
          LOG(INFO) << "Caught an out-of-gpu-memory error \"" << e.what()
                    << "\" while trying to render the vega. Attempting retry #"
                    << retry_cnt << ".";
          return check_oom(render_handler, call_f_w_retry_cnt);
        }
        LOG(INFO) << "Caught an out-of-gpu-memory error while trying to render the "
                     "vega but didn't retry because it took "
                  << time_ms << "ms on the first attempt. Retry threshold is "
                  << render_handler.render_oom_retry_threshold_ << "ms.";
      }
      std::rethrow_exception(std::current_exception());
    }
  }
#endif

 private:
  MapDRenderHandler(MapDHandler* mapd_handler,
                    const size_t render_mem_bytes,
                    const size_t render_poly_cache_bytes,
                    const int num_gpus,
                    const int start_gpu,
                    const bool enable_spirv,
                    const bool enable_auto_clear_render_mem,
                    const int render_oom_retry_threshold,
                    const MapDParameters mapd_parameters);

  void disconnect(const TSessionId& session);

  void render_vega(TRenderResult& _return,
                   const std::shared_ptr<Catalog_Namespace::SessionInfo> session_info,
                   const int64_t widget_id,
                   const std::string& vega_json,
                   const int32_t compression_level,
                   const std::string& nonce);

  void start_render_query(TPendingRenderQuery& _return,
                          const TSessionId& session,
                          const int64_t widget_id,
                          const int16_t node_idx,
                          const std::string& vega_json);

  void execute_next_render_step(TRenderStepResult& _return,
                                const TPendingRenderQuery& pending_render,
                                const TRenderAggDataMap& merged_data);

  using VegaTableColNamesMap = std::map<std::string, std::vector<std::string>>;
  static std::string dump_table_col_names(const VegaTableColNamesMap& table_col_names);
  void get_result_row_for_pixel(
      TPixelTableRowResult& _return,
      const std::shared_ptr<Catalog_Namespace::SessionInfo> session_info,
      const int64_t widget_id,
      const TPixel& pixel,
      const VegaTableColNamesMap& table_col_names,
      const bool column_format,
      const int32_t pixelRadius,
      const std::string& nonce);

  void clear_gpu_memory();
  void clear_gpu_memory_impl();
  void clear_cpu_memory();

  ::QueryRenderer::QueryRenderManager* get_render_manager();

  void handle_ddl(Parser::DDLStmt*);
  void shutdown();

  std::string parse_to_ra(const std::string& query_str, RenderInfo& render_info);

  std::mutex render_mutex_;
  MapDHandler* mapd_handler_;
  const bool enable_auto_clear_render_mem_;
  const int render_oom_retry_threshold_;
  MapDParameters mapd_parameters_;

#ifdef HAVE_RENDERING
  std::unique_ptr<::QueryRenderer::QueryRenderManager> render_manager_;

  void start_render_query_impl_(
      TPendingRenderQuery& _return,
      std::shared_ptr<const ::QueryRenderer::RenderSession> render_session,
      const int16_t node_idx,
      const std::string& vega_json,
      const int64_t requested_render_id = -1);
#endif  // HAVE_RENDERING

  friend class MapDHandler;
  friend struct ::QueryRenderer::SQLSelectedTablesBuilder;
};

#endif /* MAPDRENDERHANDLER_H_ */
