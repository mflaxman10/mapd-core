#pragma once

#include "ExecuteRenderInterface/MapDRenderHandlerImpl.h"
#include "ExecuteRenderInterface/RenderQueryUtils/RenderQueryExecutionOptions.h"
#include "QueryEngine/Descriptors/RelAlgExecutionDescriptor.h"
#include "QueryRenderer/Interface/RenderQueryRunnerInterface.h"

class LeafAggregator;

namespace QueryRenderer {

class RenderQueryRunner : public RenderQueryRunnerInterface {
 public:
  explicit RenderQueryRunner(MapDHandler& mapd_handler,
                             MapDRenderHandler::Impl& render_handler,
                             QueryRenderManager& render_manager,
                             const std::shared_ptr<const RenderSession> render_session);

  RenderQueryRunner() = delete;
  ~RenderQueryRunner() override = default;

  void notifyQueryExecutionComplete() const final;

  RenderInfo& getRenderInfo() { return render_info_; }
  QueryRenderManager& getRenderManager() { return render_manager_; }
  MapDRenderHandler::Impl& getMapDRenderHandler() { return render_handler_; }
  RenderQueryExecutionOptions getRenderQueryExecutionOptions() const {
    return render_query_exec_opts_;
  }

  inline const Executor& getExecutor() const {
    CHECK(executor_);
    return *executor_;
  }

  inline Executor& getExecutor() {
    CHECK(executor_);
    return *executor_;
  }

  RenderQueryParseData executeQueryParse(
      RenderQueryExecuteTimer& render_timer,
      const std::string& query_str,
      const JSONLocation*,
      const RenderQueryOptions& query_opts,
      const RenderQuerySpecialtyType render_query_type) final;

  RenderQueryExecuteData executeQuery(RenderQueryExecuteTimer& render_timer,
                                      const std::string& query_str,
                                      const JSONLocation* data_loc,
                                      const RenderQueryOptions& query_opts,
                                      const RenderQuerySpecialtyType render_query_type,
                                      bool force_non_in_situ_render = false) final;

  std::vector<int32_t> getStringIds(const std::string& col_name,
                                    const std::vector<std::string>& col_vals,
                                    const QueryDataLayout* query_data_layout,
                                    const ResultSet* results,
                                    const bool warn = false) const final;

  std::vector<std::string> getStringsFromIds(const std::string& col_name,
                                             const std::vector<int32_t>& ids,
                                             const QueryDataLayout* query_data_layout,
                                             const ResultSet* results) const final;

  inline static std::string parseToRA(MapDRenderHandler::Impl& render_handler,
                                      const std::string& sql_str,
                                      RenderInfo& render_info) {
    return render_handler.parse_to_ra(sql_str, render_info);
  }

  static ExecutionResult validateQuery(
      Executor& executor,
      RenderInfo& render_info,
      const std::string& query_ra,
      const RenderQueryExecutionOptions& render_query_exec_opts);

  static ExecutionResult executeQuery(
      Executor& executor,
      RenderInfo& render_info,
      LeafAggregator* leaf_aggregator,
      const std::string& query_ra,
      const RenderQueryExecutionOptions& render_query_exec_opts);

 protected:
  MapDRenderHandler::Impl& render_handler_;
  QueryRenderManager& render_manager_;
  std::shared_ptr<Executor> executor_;

  // NOTE: need to put the render_info in this class so that it is properly
  // destroyed before exception handling one level up. This is to ensure that the
  // render_allocator unmaps its buffers beforehand as cleanly as possible.
  RenderInfo render_info_;

  RenderQueryExecutionOptions render_query_exec_opts_;

  virtual RenderQueryExecuteData executeRenderQueryImpl(
      RenderQueryExecuteTimer& render_timer,
      const std::string& query_str,
      const std::string& query_ra,
      const JSONLocation* data_loc,
      const RenderQuerySpecialtyType render_query_type);

  void initRenderAllocator();

  SQLSelectedTableContainer getReferencedTablesPostQueryRun(
      const std::string& query_str,
      const RenderQuerySpecialtyType render_query_type);

  std::pair<ExecutionResult, QueryDataLayoutShPtr> getDataLayoutFromQueryRA(
      const std::string& query_ra);

  RenderQueryExecuteData executeRenderQuery(
      RenderQueryExecuteTimer& render_timer,
      const std::string& query_ra,
      const std::string& query_str,
      const JSONLocation* data_loc,
      const RenderQuerySpecialtyType render_query_type);
};

}  // namespace QueryRenderer
