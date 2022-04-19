#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpEvaluator.h"

namespace QueryRenderer {

class SumOp;

class SumOpEvaluator : public ThrustSumOpEvaluator {
 public:
  SumOpEvaluator(const SumOp* parent_xform_op);

  OpType getOpType() const final;

 private:
  AggDataList runOp(DataMgrThrustContext& thrust_context,
                    const InteropBufferInfo& interop_buffer_info,
                    const LayoutAttrInfo& input_info,
                    const QueryDataType column_data_type,
                    const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col) final;
};

}  // namespace QueryRenderer
