#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpInterface.h"

namespace QueryRenderer {

class CountOp;

class CountOpEvaluator : public ThrustCountOpEvaluator<CountOpEvaluator> {
 public:
  CountOpEvaluator(const CountOp* parent_count_op);
  ~CountOpEvaluator() final = default;

  OpType getOpType() const final;
};

}  // namespace QueryRenderer
