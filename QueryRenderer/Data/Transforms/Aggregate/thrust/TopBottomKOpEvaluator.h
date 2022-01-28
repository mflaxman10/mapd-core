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
  static OpEvaluatorShPtr mergeEvaluators(std::vector<OpEvaluatorShPtr>& evaluator_data);
  static void validateData(const AggDataList& data);

 private:
  void runOpFromDepResults(const OpEvaluatorShPtr& distinct_histogram_op) final;

  void initWithEmptyData(const QueryDataType data_type) final;
  void initWithNullData(const QueryDataType data_type) final;

  const bool asc_;
  const uint16_t k_;

  friend class OpEvaluator;
  friend class ThrustDepResultOpEvaluator;
};

}  // namespace QueryRenderer
