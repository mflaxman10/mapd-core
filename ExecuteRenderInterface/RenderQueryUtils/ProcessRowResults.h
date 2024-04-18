#pragma once

#include <cstdint>

class ExecutionResult;
class JSONLocation;
class RenderInfo;
namespace Catalog_Namespace {
class SessionInfo;
}

namespace QueryRenderer {

class QueryRenderManager;

// POINT, MULTIPOINT, LINESTRING, MULTILINESTRING
uint64_t process_rows_in_situ(RenderInfo& render_info);

// scalar points only
uint64_t process_rows_non_in_situ(QueryRenderManager& render_manager,
                                  const ExecutionResult& results,
                                  const Catalog_Namespace::SessionInfo& session,
                                  const JSONLocation* data_loc,
                                  RenderInfo& render_info);

}  // namespace QueryRenderer
