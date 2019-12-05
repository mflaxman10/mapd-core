#pragma once

#ifdef MAPD_EDITION_EE

#include "ThriftHandler/ee/Rendering/RenderQueryRunner.h"

namespace QueryRenderer {

class RenderQueryRunnerAgg : public RenderQueryRunner {
 public:
  explicit RenderQueryRunnerAgg(
      MapDHandler& mapd_handler,
      MapDRenderHandler& mapd_render_handler,
      QueryRenderManager& render_manager,
      const std::shared_ptr<const RenderSession> render_session);
  RenderQueryRunnerAgg() = delete;

  static bool isAggregateQuery(const std::string& query_ra,
                               const Catalog_Namespace::SessionInfo& session_info);

 private:
  LeafAggregator& leaf_aggregator_;

  RenderQueryExecuteData executeRenderQueryImpl(
      RenderQueryExecuteTimer& render_timer,
      const std::string& query_str,
      const std::string& query_ra,
      const JSONLocation* data_loc,
      const RenderQuerySpecialtyType render_query_type) final;

  static RenderQueryExecuteData executeAggRenderQuery(
      LeafAggregator& leaf_aggregator,
      MapDRenderHandler& render_handler,
      RenderQueryExecuteTimer& render_timer,
      const std::string& query_ra,
      const std::string& query_str,
      Executor& executor,
      const JSONLocation* data_loc,
      RenderInfo& render_info,
      const RenderQuerySpecialtyType render_query_type,
      const RenderQueryExecutionOptions& render_query_exec_opts);
};

}  // namespace QueryRenderer

#endif  // MAPD_EDITION_EE
