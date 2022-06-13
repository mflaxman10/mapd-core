#include "QueryRenderer/Data/Transforms/Aggregate/thrust/TopBottomKOpEvaluator.h"

#include "QueryRenderer/Data/Transforms/Aggregate/Ops/TopBottomKOp.h"

namespace QueryRenderer {

TopBottomKOpEvaluator::TopBottomKOpEvaluator(const TopBottomKOp* parent_xform_op)
    : ThrustDepOpEvaluator<TopBottomKOpEvaluator>(parent_xform_op), asc_{false}, k_{0} {}
TopBottomKOpEvaluator::TopBottomKOpEvaluator(const TopBottomKOp* parent_xform_op,
                                             const bool ascending,
                                             const uint16_t k)
    : ThrustDepOpEvaluator<TopBottomKOpEvaluator>(parent_xform_op)
    , asc_{ascending}
    , k_{k} {}

OpType TopBottomKOpEvaluator::getOpType() const {
  return TopBottomKOp::operatorType(asc_);
}

}  // namespace QueryRenderer
