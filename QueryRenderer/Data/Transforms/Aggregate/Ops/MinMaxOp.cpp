#include "QueryRenderer/Data/Transforms/Aggregate/Ops/MinMaxOp.h"

#include "QueryRenderer/Data/Transforms/Aggregate/EvaluateUtils.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/MinMaxOpEvaluator.h"

namespace QueryRenderer {

const XformOp::EvalResult MinOp::evaluateOp(const std::string& evaluator_name,
                                            InteropBufferMgr* mapped_buffers,
                                            const EvaluatedDepOpMap& dependency_results) {
  auto op_evaluator = std::make_shared<Evaluator>(this);
  return EvaluateUtils::evaluateThrustOperator(*this,
                                               *op_evaluator,
                                               parent_xform_.lock(),
                                               inputs_,
                                               getDataMgr(),
                                               getRenderContextNonConst(),
                                               evaluator_name,
                                               mapped_buffers,
                                               true);
}

void MinOp::mergeResults(AggDataList& merged_results,
                         const AggDataList& results_to_merge) {
  ThrustOpEvaluatorUtils::checkSingleValueResultsForMerge(merged_results,
                                                          results_to_merge);
  *(merged_results[0]) =
      std::min(*(merged_results[0]), *(results_to_merge[0]), AnyDataType::minCompare);
}

AggDataList MinOp::createEmptyData(const QueryDataType data_type) {
  return createNullData(data_type);
}

AggDataList MinOp::createNullData(const QueryDataType data_type) {
  return ThrustOpEvaluatorUtils::createSingularNullFromType(data_type);
}

const XformOp::EvalResult MaxOp::evaluateOp(const std::string& evaluator_name,
                                            InteropBufferMgr* mapped_buffers,
                                            const EvaluatedDepOpMap& dependency_results) {
  auto op_evaluator = std::make_shared<Evaluator>(this);
  return EvaluateUtils::evaluateThrustOperator(*this,
                                               *op_evaluator,
                                               parent_xform_.lock(),
                                               inputs_,
                                               getDataMgr(),
                                               getRenderContextNonConst(),
                                               evaluator_name,
                                               mapped_buffers,
                                               true);
}

AggDataList MaxOp::createEmptyData(const QueryDataType data_type) {
  return MinOp::createEmptyData(data_type);
}

AggDataList MaxOp::createNullData(const QueryDataType data_type) {
  return MinOp::createNullData(data_type);
}

void MaxOp::mergeResults(AggDataList& merged_results,
                         const AggDataList& results_to_merge) {
  ThrustOpEvaluatorUtils::checkSingleValueResultsForMerge(merged_results,
                                                          results_to_merge);
  *(merged_results[0]) =
      std::max(*(merged_results[0]), *(results_to_merge[0]), AnyDataType::maxCompare);
}

}  // namespace QueryRenderer
