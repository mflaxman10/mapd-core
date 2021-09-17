#pragma once

#ifdef MAPD_EDITION_EE

#include "ExecuteRenderInterface/RenderQueryUtils/RenderQueryRunner.h"

namespace QueryRenderer {

class RenderQueryRunnerLeaf : public RenderQueryRunner {
 public:
  explicit RenderQueryRunnerLeaf(DBHandler& db_handler,
                                 RenderHandler::Impl& render_handler,
                                 QueryRenderManager& render_manager,
                                 const RenderSessionKey& render_session_key);
  RenderQueryRunnerLeaf() = delete;

 private:
  RenderQueryExecuteData executeRenderQueryImpl(
      RenderQueryExecuteTimer& render_timer,
      const std::string& query_str,
      const std::string& query_ra,
      RenderHandler::Impl::QueryLockState&& query_lock_state,
      const JSONLocation* data_loc,
      const RenderQuerySpecialtyType render_query_type,
      bool requires_physical_tables) final;
};

}  // namespace QueryRenderer

#endif  // MAPD_EDITION_EE
