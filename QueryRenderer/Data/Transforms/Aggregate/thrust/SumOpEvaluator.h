#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpInterface.h"

namespace QueryRenderer {

class SumOp;

class SumOpEvaluator : public ThrustCountOpEvaluator<SumOpEvaluator> {
 public:
  SumOpEvaluator(const SumOp* parent_xform_op);
  ~SumOpEvaluator() final = default;

  OpType getOpType() const final;
};

}  // namespace QueryRenderer
