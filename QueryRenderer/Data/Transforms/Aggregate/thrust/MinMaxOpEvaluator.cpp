#include "QueryRenderer/Data/Transforms/Aggregate/thrust/MinMaxOpEvaluator.h"

#include "QueryRenderer/Data/Transforms/Aggregate/Ops/MinMaxOp.h"

namespace QueryRenderer {

template <>
void MinMaxOpEvaluator<MinOp>::merge(const OpEvaluator& op) {
  auto const& op_results = op.getResults();
  ThrustOpEvaluatorUtils::checkSingleValueResultsForMerge(results_, op_results);
  *(results_[0]) = std::min(*(results_[0]), *(op_results[0]), AnyDataType::minCompare);
}

template <>
void MinMaxOpEvaluator<MinOp>::validateData(const AggDataList& data) {
  ThrustOpEvaluatorUtils::checkSingleValueResults(data);
  CHECK(!data[0]->isVector());
}

template <>
void MinMaxOpEvaluator<MaxOp>::merge(const OpEvaluator& op) {
  auto const& op_results = op.getResults();
  ThrustOpEvaluatorUtils::checkSingleValueResultsForMerge(results_, op_results);
  *(results_[0]) = std::max(*(results_[0]), *(op_results[0]), AnyDataType::maxCompare);
}

template <>
void MinMaxOpEvaluator<MaxOp>::validateData(const AggDataList& data) {
  ThrustOpEvaluatorUtils::checkSingleValueResults(data);
  CHECK(!data[0]->isVector());
}

}  // namespace QueryRenderer
