#include "QueryRenderer/Data/Transforms/Aggregate/thrust/SqDiffSumOpEvaluator.h"

#include "QueryRenderer/Data/Transforms/Aggregate/Ops/SqDiffSumOp.h"

namespace QueryRenderer {

SqDiffSumOpEvaluator::SqDiffSumOpEvaluator(const SqDiffSumOp* parent_xform_op)
    : ThrustCountOpEvaluator<SqDiffSumOpEvaluator>(parent_xform_op) {}

SqDiffSumOpEvaluator::SqDiffSumOpEvaluator(const SqDiffSumOp* parent_xform_op,
                                           const AggDataList& avg_op_result)
    : ThrustCountOpEvaluator<SqDiffSumOpEvaluator>(parent_xform_op) {
  CHECK_EQ(avg_op_result.size(), 1u);
  avg_result_ = avg_op_result[0];
  CHECK(avg_result_);
}

OpType SqDiffSumOpEvaluator::getOpType() const {
  return SqDiffSumOp::operatorType();
}

}  // namespace QueryRenderer
