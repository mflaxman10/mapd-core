#ifndef QUERYRENDERER_THRIFTUTILS_H_
#define QUERYRENDERER_THRIFTUTILS_H_

#include "Types.h"
#include "gen-cpp/mapd_types.h"

namespace QueryRenderer {

AggDataMap convertThriftAggDataMap(const TRenderDataAggMap& merged_data);
void convertAggDataMapForThrift(TRenderDataAggMap& thrift_merge_data, const AggDataMap& merge_data);

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_THRIFTUTILS_H_
