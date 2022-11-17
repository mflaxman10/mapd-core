#pragma once

#include <memory>

#include "ExecuteRenderInterface/RenderQueryUtils/Metadata/RasterMeshMetadata.h"
#include "QueryRenderer/QueryRenderManager.h"
#include "QueryRenderer/Utils/RapidJSONUtils.h"

class ResultSet;
class ExecutionResult;
class RenderInfo;

namespace QueryRenderer {

struct RenderResultProcessor {
  static uint64_t renderPointsNonInSitu(const ExecutionResult& results,
                                        const Catalog_Namespace::SessionInfo& session,
                                        const JSONLocation* data_loc,
                                        RenderInfo& render_info);

  static uint64_t renderPointsInSitu(RenderInfo& render_info);

  static uint64_t renderPolygonsNonInSitu(QueryRenderManager& render_manager,
                                          const ExecutionResult& results,
                                          const Catalog_Namespace::SessionInfo& session,
                                          const JSONLocation* data_loc,
                                          RenderInfo& render_info);

  static uint64_t renderLinesNonInSitu(QueryRenderManager& render_manager,
                                       const ExecutionResult& results,
                                       const Catalog_Namespace::SessionInfo& session,
                                       const JSONLocation* data_loc,
                                       RenderInfo& render_info);

  enum class InSituGeoRenderType { kPOLYGONS, kLINES };

  static uint64_t renderGeoInSitu(QueryRenderManager& render_manager,
                                  const InSituGeoRenderType in_situ_geo_render_type,
                                  const ExecutionResult& results,
                                  const Catalog_Namespace::SessionInfo& session,
                                  const JSONLocation* data_loc,
                                  RenderInfo& render_info);

  static uint64_t processRasterMeshNonInsitu(
      QueryRenderManager& render_manager,
      const ExecutionResult& results,
      const RasterMeshMetadata& raster_mesh_metadata,
      const JSONLocation& data_loc,
      RenderInfo& render_info);

  static uint64_t processCrossSectionNonInsitu(
      QueryRenderManager& render_manager,
      const ExecutionResult& results,
      const CrossSectionMetadata& cross_section_metadata,
      const JSONLocation& data_loc,
      RenderInfo& render_info);
};

}  // namespace QueryRenderer
