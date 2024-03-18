#include "QueryRenderer/Data/BaseEmbeddedDataTable.h"

#include "QueryRenderer/QueryRendererContext.h"

namespace QueryRenderer {

BaseEmbeddedDataTable::BaseEmbeddedDataTable(
    QueryRendererContext& ctx,
    const std::string& name,
    const JSONLocation& json_loc,
    const RenderQuerySpecialtyType render_query_type)
    : JSONRefObject(ctx, RefType::kData, name, json_loc.getPathRef()) {}

}  // namespace QueryRenderer
