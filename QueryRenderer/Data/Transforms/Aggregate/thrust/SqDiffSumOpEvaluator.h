#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpInterface.h"

namespace QueryRenderer {

class SqDiffSumOp;

class SqDiffSumOpEvaluator : public ThrustCountOpEvaluator<SqDiffSumOpEvaluator> {
 public:
  SqDiffSumOpEvaluator(const SqDiffSumOp* parent_xform_op);
  SqDiffSumOpEvaluator(const SqDiffSumOp* parent_xform_op,
                       const AggDataList& avg_op_result);
  ~SqDiffSumOpEvaluator() final = default;

  OpType getOpType() const final;

  const AnyDataType& getAvgResult() const {
    CHECK(avg_result_);
    return *avg_result_;
  }

 private:
  std::shared_ptr<AnyDataType> avg_result_;
};

}  // namespace QueryRenderer
