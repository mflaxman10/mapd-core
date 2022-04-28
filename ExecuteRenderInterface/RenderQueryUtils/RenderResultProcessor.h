#pragma once

#include <memory>

#include "QueryRenderer/QueryRenderManager.h"
#include "QueryRenderer/Utils/RapidJSONUtils.h"

class Executor;
class ResultSet;
class ExecutionResult;
class RenderInfo;

namespace QueryRenderer {

struct RenderResultProcessor {
  static uint64_t renderPointsNonInSitu(const Executor& executor,
                                        const std::string& queryStr,
                                        const ExecutionResult& results,
                                        const Catalog_Namespace::SessionInfo& session,
                                        const JSONLocation* data_loc,
                                        RenderInfo& render_info);

  static uint64_t renderPointsInSitu(const Executor& executor, RenderInfo& render_info);

  static uint64_t renderPolygonsNonInSitu(const Executor& executor,
                                          QueryRenderManager& render_manager,
                                          const std::string& queryStr,
                                          const ExecutionResult& results,
                                          const Catalog_Namespace::SessionInfo& session,
                                          const JSONLocation* data_loc,
                                          RenderInfo& render_info);

  static uint64_t renderLinesNonInSitu(const Executor& executor,
                                       QueryRenderManager& render_manager,
                                       const std::string& queryStr,
                                       const ExecutionResult& results,
                                       const Catalog_Namespace::SessionInfo& session,
                                       const JSONLocation* data_loc,
                                       RenderInfo& render_info);

  enum class InSituGeoRenderType { kPOLYGONS, kLINES };

  static uint64_t renderGeoInSitu(const Executor& executor,
                                  QueryRenderManager& render_manager,
                                  const InSituGeoRenderType in_situ_geo_render_type,
                                  const std::string& queryStr,
                                  const ExecutionResult& results,
                                  const Catalog_Namespace::SessionInfo& session,
                                  const JSONLocation* data_loc,
                                  RenderInfo& render_info);

  static std::vector<int32_t> getStringIds(const Executor& executor,
                                           const std::string& col_name,
                                           const std::vector<std::string>& col_vals,
                                           const QueryDataLayout* query_data_layout,
                                           const ResultSet* results,
                                           const bool warn = false);

  static std::vector<std::string> getStringsFromIds(
      const Executor& executor,
      const std::string& col_name,
      const std::vector<int32_t>& ids,
      const QueryDataLayout* query_data_layout,
      const ResultSet* results);
};

}  // namespace QueryRenderer
