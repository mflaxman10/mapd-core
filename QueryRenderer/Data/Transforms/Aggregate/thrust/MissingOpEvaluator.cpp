#include "QueryRenderer/Data/Transforms/Aggregate/thrust/MissingOpEvaluator.h"

#include "QueryRenderer/Data/Transforms/Aggregate/Ops/MissingOp.h"

namespace QueryRenderer {

MissingOpEvaluator::MissingOpEvaluator(const MissingOp* parent_missing_op)
    : ThrustCountOpEvaluator<MissingOpEvaluator>(parent_missing_op) {}

OpType MissingOpEvaluator::getOpType() const {
  return MissingOp::operatorType();
}

}  // namespace QueryRenderer
