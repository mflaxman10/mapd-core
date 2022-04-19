#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpEvaluator.h"

namespace QueryRenderer {

class TopBottomKOp;

class TopBottomKOpEvaluator : public ThrustDepResultOpEvaluator {
 public:
  TopBottomKOpEvaluator(const TopBottomKOp* parent_xform_op);
  TopBottomKOpEvaluator(const TopBottomKOp* parent_xform_op,
                        const bool ascending,
                        const uint16_t k);

  OpType getOpType() const final;
  void mergeAndApplyResults(std::vector<AggDataList>&& evaluator_results) final;

  void initWithEmptyData(const QueryDataType data_type) final;
  void initWithNullData(const QueryDataType data_type) final;

  AggDataList runOpFromDepResults(DataMgrThrustContext& thrust_context,
                                  const OpEvaluatorShPtr& distinct_histogram_op) final;

 private:
  void validateResults() const final;

  const bool asc_;
  const uint16_t k_;
};

}  // namespace QueryRenderer
