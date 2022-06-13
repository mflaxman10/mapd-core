#include "QueryRenderer/Data/Transforms/Aggregate/Ops/CountOp.h"

#include "QueryRenderer/Data/Transforms/Aggregate/EvaluateUtils.h"
#include "QueryRenderer/Data/Transforms/Aggregate/ValidateUtils.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/CountOpEvaluator.h"
#include "QueryRenderer/Data/Transforms/BaseXform.h"

namespace QueryRenderer {

/*********************** COUNT evaluation ***********************/
void CountOp::validateInputs() const {
  auto const parent_xform = parent_xform_.lock();
  CHECK(parent_xform);
  auto in_data = parent_xform->getInputDataTable();
  CHECK(in_data);
  ValidateUtils::validateNumOrDictEncodedStrInput(in_data, inputs_, this);
}

const XformOp::EvalResult CountOp::evaluateOp(
    const std::string& evaluator_name,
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

AggDataList CountOp::createEmptyData(const QueryDataType data_type) {
  return {std::make_shared<AnyDataType>(QueryDataType::UINT, uint32_t(0))};
}

AggDataList CountOp::createNullData(const QueryDataType data_type) {
  return createEmptyData(data_type);
}

void CountOp::mergeResults(AggDataList& merged_results,
                           const AggDataList& results_to_merge) {
  ThrustOpEvaluatorUtils::checkSingleValueResultsForMerge(merged_results,
                                                          results_to_merge);
  *(merged_results[0]) += *(results_to_merge[0]);
}

}  // namespace QueryRenderer
