#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpEvaluator.h"

namespace QueryRenderer {

class MissingOp;

class MissingOpEvaluator : public ThrustCountOpEvaluator<MissingOpEvaluator> {
 public:
  MissingOpEvaluator(const MissingOp* parent_missing_op);
  ~MissingOpEvaluator() final = default;

  OpType getOpType() const final;
};

}  // namespace QueryRenderer
