#include "QueryRenderer/Data/Transforms/Aggregate/thrust/MinMaxOpEvaluator.h"

#include "QueryRenderer/Data/Transforms/Aggregate/Ops/MinMaxOp.h"

namespace QueryRenderer {

template <>
void MinMaxOpEvaluator<MinOp>::mergeResults(const AggDataList& results) {
  ThrustOpEvaluatorUtils::checkSingleValueResultsForMerge(results_, results);
  *(results_[0]) = std::min(*(results_[0]), *(results[0]), AnyDataType::minCompare);
}

template <>
void MinMaxOpEvaluator<MinOp>::validateResults() const {
  ThrustOpEvaluatorUtils::checkSingleValueResults(results_);
  CHECK(!results_[0]->isVector());
}

template <>
void MinMaxOpEvaluator<MaxOp>::mergeResults(const AggDataList& results) {
  ThrustOpEvaluatorUtils::checkSingleValueResultsForMerge(results_, results);
  *(results_[0]) = std::max(*(results_[0]), *(results[0]), AnyDataType::maxCompare);
}

template <>
void MinMaxOpEvaluator<MaxOp>::validateResults() const {
  ThrustOpEvaluatorUtils::checkSingleValueResults(results_);
  CHECK(!results_[0]->isVector());
}

}  // namespace QueryRenderer
