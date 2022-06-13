#include "QueryRenderer/Data/Transforms/Aggregate/thrust/DistinctHistogramOpEvaluator.h"

#include "QueryRenderer/Data/Transforms/Aggregate/Ops/DistinctHistogramOp.h"

namespace QueryRenderer {

DistinctHistogramOpEvaluator::DistinctHistogramOpEvaluator(
    const DistinctHistogramOp* parent_xform_op)
    : ThrustOpEvaluator<DistinctHistogramOpEvaluator>(parent_xform_op), props_{} {}

DistinctHistogramOpEvaluator::DistinctHistogramOpEvaluator(
    const DistinctHistogramOp* parent_xform_op,
    const DistinctHistogramProps& props)
    : ThrustOpEvaluator<DistinctHistogramOpEvaluator>(parent_xform_op), props_{props} {}

DistinctHistogramOpEvaluator::DistinctHistogramOpEvaluator(
    const DistinctHistogramOp* parent_xform_op,
    const std::vector<AnyDataType>& deserialized_props)
    : ThrustOpEvaluator<DistinctHistogramOpEvaluator>(parent_xform_op)
    , props_{deserialized_props} {}

OpType DistinctHistogramOpEvaluator::getOpType() const {
  return DistinctHistogramOp::operatorType();
}

}  // namespace QueryRenderer
