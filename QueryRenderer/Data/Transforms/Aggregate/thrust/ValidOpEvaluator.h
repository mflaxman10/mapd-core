#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpInterface.h"

namespace QueryRenderer {

class ValidOp;

class ValidOpEvaluator : public ThrustCountOpEvaluator<ValidOpEvaluator> {
 public:
  ValidOpEvaluator(const ValidOp* parent_valid_op);
  ~ValidOpEvaluator() final = default;

  OpType getOpType() const final;
};

}  // namespace QueryRenderer
