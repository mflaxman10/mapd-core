#include "QueryRenderer/Data/Transforms/Aggregate/thrust/CountOpEvaluator.h"

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/Ops/Utils.h"
#include "QueryRenderer/Utils/thrust/ThrustBufferColumn.h"

namespace QueryRenderer {

/*********************** COUNT evaluator ***********************/
AggDataList CountOpEvaluator::runOp(
    DataMgrThrustContext& thrust_context,
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t>>& key_col) {
  uint32_t val{0};
  if (key_col) {
    val = ::thrust::count_if(thrust_context.device_policy,
                             key_col->begin(),
                             key_col->end(),
                             detail::is_valid(interop_buffer_info.invalid_key));
  } else {
    val = interop_buffer_info.layout_buffer->getLayoutManager().numItems(
        input_info.buffer_layout);
  }
  return {std::make_shared<AnyDataType>(QueryDataType::UINT, val)};
}

}  // namespace QueryRenderer
