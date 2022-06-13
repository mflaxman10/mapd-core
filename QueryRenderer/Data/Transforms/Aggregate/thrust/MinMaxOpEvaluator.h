#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpInterface.h"

namespace QueryRenderer {

class MinOp;
class MaxOp;

template <typename AggOp>
class MinMaxOpEvaluator : public ThrustOpEvaluator<MinMaxOpEvaluator<AggOp>> {
 public:
  MinMaxOpEvaluator(const AggOp* parent_xform_op)
      : ThrustOpEvaluator<MinMaxOpEvaluator<AggOp>>(parent_xform_op) {}
  ~MinMaxOpEvaluator() final = default;

  OpType getOpType() const final { return AggOp::operatorType(); }
};

}  // namespace QueryRenderer
