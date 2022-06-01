#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpEvaluator.h"

namespace QueryRenderer {

class MinOp;
class MaxOp;

template <typename AggOp>
class MinMaxOpEvaluator : public ThrustOpEvaluator<MinMaxOpEvaluator<AggOp>> {
 public:
  MinMaxOpEvaluator(const AggOp* parent_xform_op)
      : ThrustOpEvaluator<MinMaxOpEvaluator<AggOp>>(parent_xform_op) {}
  ~MinMaxOpEvaluator() final = default;

  OpType getOpType() const final { return AggOp::operatorType(); }
  void mergeResults(const AggDataList& results) final { UNREACHABLE(); }

  void initWithNullData(const QueryDataType data_type) override {
    this->results_ = BaseThrustOpEvaluator::createSingularNullFromType(data_type);
  }

  void initWithEmptyData(const QueryDataType data_type) override {
    initWithNullData(data_type);
  }

 private:
  void validateResults() const final { UNREACHABLE(); }
};

// min operator specializations
template <>
void MinMaxOpEvaluator<MinOp>::mergeResults(const AggDataList& results);

template <>
void MinMaxOpEvaluator<MinOp>::validateResults() const;

// max operator specializations
template <>
void MinMaxOpEvaluator<MaxOp>::mergeResults(const AggDataList& results);

template <>
void MinMaxOpEvaluator<MaxOp>::validateResults() const;

}  // namespace QueryRenderer
