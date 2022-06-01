#include "QueryRenderer/Data/Transforms/Aggregate/thrust/CountOpEvaluator.h"

#include "QueryRenderer/Data/Transforms/Aggregate/Ops/CountOp.h"

namespace QueryRenderer {

CountOpEvaluator::CountOpEvaluator(const CountOp* parent_count_op)
    : ThrustCountOpEvaluator<CountOpEvaluator>(parent_count_op) {}

OpType CountOpEvaluator::getOpType() const {
  return CountOp::operatorType();
}

}  // namespace QueryRenderer
