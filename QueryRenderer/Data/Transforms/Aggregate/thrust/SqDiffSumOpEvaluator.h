#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpEvaluator.h"

namespace QueryRenderer {

class SqDiffSumOp;

class SqDiffSumOpEvaluator : public ThrustSumOpEvaluator {
 public:
  SqDiffSumOpEvaluator(const SqDiffSumOp* parent_xform_op);
  SqDiffSumOpEvaluator(const SqDiffSumOp* parent_xform_op,
                       const OpEvaluatorShPtr& avg_op);

  OpType getOpType() const final;

  void initWithNullData(const QueryDataType data_type) final;
  void initWithEmptyData(const QueryDataType data_type) final;

 private:
  AggDataList runOp(DataMgrThrustContext& thrust_context,
                    const InteropBufferInfo& interop_buffer_info,
                    const LayoutAttrInfo& input_info,
                    const QueryDataType column_data_type,
                    const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col) final;

  std::shared_ptr<AnyDataType> avg_result_;
};

}  // namespace QueryRenderer
