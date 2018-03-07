#ifndef QUERYRENDERER_THRIFTUTILS_H_
#define QUERYRENDERER_THRIFTUTILS_H_

#include "RenderQueryExecuteTypes.h"
#include "gen-cpp/mapd_types.h"

namespace QueryRenderer {

std::shared_ptr<AnyDataType> convert_value_renderdatum_to_anydatatype(const TRenderDatum& data);
std::shared_ptr<AnyDataType> convert_vector_renderdatum_to_anydatatype(const TRenderDatum& data);
AggDataList convert_renderdatum_array_to_anydatatype_array(const std::vector<TRenderDatum>& renderdatum_array);
TRenderDatum convert_value_anydatatype_to_thrift(const std::shared_ptr<AnyDataType>& value);
TRenderDatum convert_vector_anydatatype_to_thrift(const std::shared_ptr<AnyDataType>& value);
std::vector<TRenderDatum> convert_anydatatype_array_to_renderdatum_array(const AggDataList& anydatatype_array);

AggDataMap convertThriftAggDataMap(const TRenderDataAggMap& merged_data);
void convertAggDataMapForThrift(TRenderDataAggMap& thrift_merge_data, const AggDataMap& merge_data);

std::unique_ptr<TRenderDataAggMap> mergeDistributedRenderStepResults(
    const std::vector<TRenderStepResult>& leaf_render_steps_data);

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_THRIFTUTILS_H_
