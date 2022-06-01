#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/Ops/DistinctHistogramProps.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpEvaluator.h"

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
  void mergeAndApplyResults(std::vector<AggDataList>&& evaluator_results) final;

  void initWithEmptyData(const QueryDataType data_type) final;
  void initWithNullData(const QueryDataType data_type) final;

  const DistinctHistogramProps& getProps() const { return props_; }

 private:
  void validateResults() const final;

  const DistinctHistogramProps props_;
};

}  // namespace QueryRenderer
