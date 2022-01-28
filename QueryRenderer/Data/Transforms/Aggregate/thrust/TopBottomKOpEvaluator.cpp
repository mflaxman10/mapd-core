#include "QueryRenderer/Data/Transforms/Aggregate/thrust/TopBottomKOpEvaluator.h"

#include "QueryRenderer/Data/Transforms/Aggregate/Ops/TopBottomKOp.h"

namespace QueryRenderer {

TopBottomKOpEvaluator::TopBottomKOpEvaluator(const TopBottomKOp* parent_xform_op)
    : ThrustDepResultOpEvaluator(parent_xform_op), asc_{false}, k_{0} {}
TopBottomKOpEvaluator::TopBottomKOpEvaluator(const TopBottomKOp* parent_xform_op,
                                             const bool ascending,
                                             const uint16_t k)
    : ThrustDepResultOpEvaluator(parent_xform_op), asc_{ascending}, k_{k} {}

OpType TopBottomKOpEvaluator::getOpType() const {
  return TopBottomKOp::operatorType(asc_);
}

OpEvaluatorShPtr TopBottomKOpEvaluator::mergeEvaluators(
    std::vector<OpEvaluatorShPtr>& evaluator_data) {
  THROW_RUNTIME_EX("TopK/BottomK merging is to be implemented.");
  return nullptr;
}

void TopBottomKOpEvaluator::validateData(const AggDataList& data) {
  ThrustOpEvaluatorUtils::checkSingleValueResults(data);
  CHECK(data[0]->isVector());
}

void TopBottomKOpEvaluator::initWithEmptyData(const QueryDataType data_type) {
  results_ = ThrustOpEvaluatorUtils::createEmptyVectorType(data_type);
}

void TopBottomKOpEvaluator::initWithNullData(const QueryDataType data_type) {
  initWithEmptyData(data_type);
}

}  // namespace QueryRenderer
