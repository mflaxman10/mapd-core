#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpEvaluator.h"

namespace QueryRenderer {

class TopBottomKOp;

class TopBottomKOpEvaluator : public ThrustDepOpEvaluator<TopBottomKOpEvaluator> {
 public:
  TopBottomKOpEvaluator(const TopBottomKOp* parent_xform_op);
  TopBottomKOpEvaluator(const TopBottomKOp* parent_xform_op,
                        const bool ascending,
                        const uint16_t k);
  ~TopBottomKOpEvaluator() final = default;

  OpType getOpType() const final;
  void mergeAndApplyResults(std::vector<AggDataList>&& evaluator_results) final;

  void initWithEmptyData(const QueryDataType data_type) final;
  void initWithNullData(const QueryDataType data_type) final;

  bool isAscending() const { return asc_; }
  uint16_t getK() const { return k_; }

 private:
  void validateResults() const final;

  const bool asc_;
  const uint16_t k_;
};

}  // namespace QueryRenderer
