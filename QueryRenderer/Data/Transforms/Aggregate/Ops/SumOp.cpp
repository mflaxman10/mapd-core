#include "QueryRenderer/Data/Transforms/Aggregate/Ops/SumOp.h"

#include "QueryRenderer/Data/Transforms/Aggregate/EvaluateUtils.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/CountOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/SumOpEvaluator.h"

namespace QueryRenderer {

const XformOp::EvalResult SumOp::evaluateOp(const std::string& evaluator_name,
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
                                               false);
}

AggDataList SumOp::createEmptyData(const QueryDataType data_type) {
  return ThrustOpEvaluatorUtils::createSingularValueFromType(data_type);
}

AggDataList SumOp::createNullData(const QueryDataType data_type) {
  return ThrustOpEvaluatorUtils::createSingularNullFromType(data_type);
}

void SumOp::mergeResults(AggDataList& merged_results,
                         const AggDataList& results_to_merge) {
  CountOp::mergeResults(merged_results, results_to_merge);
}

}  // namespace QueryRenderer
