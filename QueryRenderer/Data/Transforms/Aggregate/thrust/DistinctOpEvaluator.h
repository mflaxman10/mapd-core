#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpEvaluator.h"

namespace QueryRenderer {

class DistinctOp;

class DistinctOpEvaluator : public ThrustOpEvaluator {
 public:
  DistinctOpEvaluator(const DistinctOp* parent_xform_op);

  OpType getOpType() const final;
  void mergeAndApplyResults(std::vector<AggDataList>&& evaluator_results) final;

  void initWithEmptyData(const QueryDataType data_type) final;
  void initWithNullData(const QueryDataType data_type) final;

 private:
  AggDataList runOp(DataMgrThrustContext& thrust_context,
                    const InteropBufferInfo& interop_buffer_info,
                    const LayoutAttrInfo& input_info,
                    const QueryDataType column_data_type,
                    const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col) final;

  void validateResults() const final;
};

}  // namespace QueryRenderer
