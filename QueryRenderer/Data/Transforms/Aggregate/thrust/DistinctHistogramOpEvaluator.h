#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/Ops/DistinctHistogramProps.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpInterface.h"

namespace QueryRenderer {

class DistinctHistogramOp;

class DistinctHistogramOpEvaluator
    : public ThrustOpEvaluator<DistinctHistogramOpEvaluator> {
 public:
  DistinctHistogramOpEvaluator(const DistinctHistogramOp* parent_xform_op);
  DistinctHistogramOpEvaluator(const DistinctHistogramOp* parent_xform_op,
                               const DistinctHistogramProps& props);
  DistinctHistogramOpEvaluator(const DistinctHistogramOp* parent_xform_op,
                               const std::vector<AnyDataType>& deserialized_props);
  ~DistinctHistogramOpEvaluator() final = default;

  OpType getOpType() const final;

  const DistinctHistogramProps& getProps() const { return props_; }

 private:
  const DistinctHistogramProps props_;
};

}  // namespace QueryRenderer
