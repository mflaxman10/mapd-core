#pragma once

#include "QueryRenderer/QueryRenderManager.h"

class ResultSet;
class ExecutionResult;
class RenderInfo;

namespace QueryRenderer {

class JSONLocation;
struct RasterMeshMetadata;

struct RenderResultProcessor {
  // returns number of rows in results
  static uint64_t processExecuteQueryResults(
      QueryRenderManager& render_manager,
      const ExecutionResult& execute_results,
      const Catalog_Namespace::SessionInfo& session_info,
      const JSONLocation* data_loc,
      const RenderQuerySpecialtyType render_query_type,
      RenderInfo& render_info,
      RasterMeshMetadata* raster_mesh_metadata = nullptr);
};

}  // namespace QueryRenderer
