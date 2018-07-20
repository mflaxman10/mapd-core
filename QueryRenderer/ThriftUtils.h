#ifndef QUERYRENDERER_THRIFTUTILS_H_
#define QUERYRENDERER_THRIFTUTILS_H_

#include "RenderQueryExecuteTypes.h"
#include "gen-cpp/mapd_types.h"

namespace QueryRenderer {

AggDataList convert_renderdatum_array_to_anydatatype_array(
    const std::vector<TRenderDatum>& renderdatum_array);
std::vector<TRenderDatum> convert_anydatatype_array_to_renderdatum_array(
    const AggDataList& anydatatype_array);

AggDataMap convertThriftAggDataMap(const TRenderAggDataMap& merged_data);
size_t convertAggDataMapForThrift(TRenderAggDataMap& thrift_merge_data,
                                  const AggDataMap& merge_data);

std::unique_ptr<TRenderAggDataMap> mergeDistributedRenderStepResults(
    const std::vector<TRenderStepResult>& leaf_render_steps_data);

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_THRIFTUTILS_H_
