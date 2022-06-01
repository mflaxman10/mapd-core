#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpEvaluator.h"

namespace QueryRenderer {

class DistinctOp;

class DistinctOpEvaluator : public ThrustOpEvaluator<DistinctOpEvaluator> {
 public:
  DistinctOpEvaluator(const DistinctOp* parent_xform_op);
  ~DistinctOpEvaluator() final = default;

  OpType getOpType() const final;
  void mergeAndApplyResults(std::vector<AggDataList>&& evaluator_results) final;

  void initWithEmptyData(const QueryDataType data_type) final;
  void initWithNullData(const QueryDataType data_type) final;

 private:
  void validateResults() const final;
};

}  // namespace QueryRenderer
