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

  ServerRole getServerRole() const final { return ServerRole::kLeaf; }

 private:
  RenderQueryExecuteData executeRenderQueryImpl(
      RenderQueryExecuteTimer& render_timer,
      const std::string& query_ra,
      std::unique_ptr<RelAlgDag> rel_alg_dag,
      RenderHandler::Impl::QueryLockState&& query_lock_state,
      const JSONLocation* data_loc,
      const RenderQuerySpecialtyType render_query_type) final;
};

}  // namespace QueryRenderer

#endif  // MAPD_EDITION_EE
