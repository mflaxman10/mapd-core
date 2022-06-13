#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpInterface.h"

namespace QueryRenderer {

class DistinctOp;

class DistinctOpEvaluator : public ThrustOpEvaluator<DistinctOpEvaluator> {
 public:
  DistinctOpEvaluator(const DistinctOp* parent_xform_op);
  ~DistinctOpEvaluator() final = default;

  OpType getOpType() const final;
};

}  // namespace QueryRenderer
