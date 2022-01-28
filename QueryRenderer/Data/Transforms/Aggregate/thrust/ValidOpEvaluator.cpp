#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ValidOpEvaluator.h"

#include "QueryRenderer/Data/Transforms/Aggregate/Ops/ValidOp.h"

namespace QueryRenderer {

ValidOpEvaluator::ValidOpEvaluator(const ValidOp* parent_valid_op)
    : ThrustCountOpEvaluator(parent_valid_op) {}

OpType ValidOpEvaluator::getOpType() const {
  return ValidOp::operatorType();
}

}  // namespace QueryRenderer
