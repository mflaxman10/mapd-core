#include "QueryRenderer/Data/Transforms/Aggregate/thrust/SqDiffSumOpEvaluator.h"

#include "QueryRenderer/Data/Transforms/Aggregate/Ops/SqDiffSumOp.h"

namespace QueryRenderer {

SqDiffSumOpEvaluator::SqDiffSumOpEvaluator(const SqDiffSumOp* parent_xform_op)
    : ThrustCountOpEvaluator<SqDiffSumOpEvaluator>(parent_xform_op) {}

SqDiffSumOpEvaluator::SqDiffSumOpEvaluator(const SqDiffSumOp* parent_xform_op,
                                           const OpEvaluatorShPtr& avg_op)
    : ThrustCountOpEvaluator<SqDiffSumOpEvaluator>(parent_xform_op) {
  CHECK(avg_op);
  auto const& avg_results = avg_op->getResults();
  CHECK_EQ(avg_results.size(), 1u);
  avg_result_ = avg_results[0];
  CHECK(avg_result_);
}

OpType SqDiffSumOpEvaluator::getOpType() const {
  return SqDiffSumOp::operatorType();
}

}  // namespace QueryRenderer
