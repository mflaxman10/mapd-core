#pragma once

#ifdef MAPD_EDITION_EE

#include "ExecuteRenderInterface/RenderQueryUtils/RenderQueryRunner.h"

namespace QueryRenderer {

class RenderQueryRunnerLeaf : public RenderQueryRunner {
 public:
  explicit RenderQueryRunnerLeaf(
      MapDHandler& mapd_handler,
      MapDRenderHandler::Impl& render_handler,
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
};

}  // namespace QueryRenderer

#endif  // MAPD_EDITION_EE
