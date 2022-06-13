#include "QueryRenderer/Data/Transforms/Aggregate/thrust/DistinctOpEvaluator.h"

#include "QueryRenderer/Data/Transforms/Aggregate/Ops/DistinctOp.h"

namespace QueryRenderer {

DistinctOpEvaluator::DistinctOpEvaluator(const DistinctOp* parent_xform_op)
    : ThrustOpEvaluator<DistinctOpEvaluator>(parent_xform_op) {}

OpType DistinctOpEvaluator::getOpType() const {
  return DistinctOp::operatorType();
}

}  // namespace QueryRenderer
