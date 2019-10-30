#pragma once

#include <functional>

#include "QueryRenderer/Interface/RenderQueryExecuteData.h"
#include "QueryRenderer/Interface/RenderQueryExecuteTimer.h"
#include "Shared/Rendering/RenderQueryOptions.h"

class Executor;

namespace QueryRenderer {

class JSONLocation;
enum class RenderQuerySpecialtyType { NONE = 0, POLYS, LINES };

using QueryParseCB = std::function<RenderQueryParseData(RenderQueryExecuteTimer&,
                                                        Executor*,
                                                        const std::string&,
                                                        const JSONLocation*,
                                                        const RenderQueryOptions&,
                                                        const RenderQuerySpecialtyType)>;

using QueryExecCB = std::function<RenderQueryExecuteData(RenderQueryExecuteTimer&,
                                                         Executor*,
                                                         const std::string&,
                                                         const JSONLocation*,
                                                         const RenderQueryOptions&,
                                                         const RenderQuerySpecialtyType,
                                                         bool)>;

}  // namespace QueryRenderer
