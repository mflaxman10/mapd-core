#include "QueryRenderer/Data/Transforms/Aggregate/thrust/SumOpEvaluator.h"

#include "QueryRenderer/Data/Transforms/Aggregate/Ops/SumOp.h"

namespace QueryRenderer {

SumOpEvaluator::SumOpEvaluator(const SumOp* parent_xform_op)
    : ThrustCountOpEvaluator<SumOpEvaluator>(parent_xform_op) {}

OpType SumOpEvaluator::getOpType() const {
  return SumOp::operatorType();
}

}  // namespace QueryRenderer
