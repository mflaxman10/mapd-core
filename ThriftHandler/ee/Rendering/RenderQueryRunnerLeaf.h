#pragma once

#ifdef MAPD_EDITION_EE

#include "ThriftHandler/ee/Rendering/RenderQueryRunner.h"

namespace QueryRenderer {

class RenderQueryRunnerLeaf : public RenderQueryRunner {
 public:
  explicit RenderQueryRunnerLeaf(
      MapDHandler& mapd_handler,
      MapDRenderHandler& mapd_render_handler,
      QueryRenderManager& render_manager,
      const std::shared_ptr<const RenderSession> render_session);
  RenderQueryRunnerLeaf() = delete;

 private:
  RenderQueryExecuteData executeRenderQueryImpl(
      RenderQueryExecuteTimer& render_timer,
      const std::string& query_str,
      const std::string& query_ra,
      const JSONLocation* data_loc,
      const RenderQuerySpecialtyType render_query_type) final;

  static RenderQueryExecuteData executeLeafRenderQuery(
      MapDRenderHandler& render_handler,
      const std::string& query_ra,
      Executor& executor,
      QueryRenderManager& render_manager,
      RenderInfo& render_info,
      const std::string& query_str,
      const JSONLocation* data_loc,
      RenderQueryExecuteTimer& render_timer,
      const RenderQuerySpecialtyType render_query_type,
      const RenderQueryExecutionOptions& render_query_exec_opts);
};

}  // namespace QueryRenderer

#endif  // MAPD_EDITION_EE
