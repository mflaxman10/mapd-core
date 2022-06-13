#include "QueryRenderer/Data/Transforms/Aggregate/Ops/ValidOp.h"

#include "QueryRenderer/Data/Transforms/Aggregate/EvaluateUtils.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/CountOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/ValidateUtils.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ValidOpEvaluator.h"
#include "QueryRenderer/Data/Transforms/BaseXform.h"

namespace QueryRenderer {

/*********************** VALID evaluation ***********************/
void ValidOp::validateInputs() const {
  auto const parent_xform = parent_xform_.lock();
  CHECK(parent_xform);
  auto in_data = parent_xform->getInputDataTable();
  CHECK(in_data);
  ValidateUtils::validateNumOrDictEncodedStrInput(in_data, inputs_, this);
}

const XformOp::EvalResult ValidOp::evaluateOp(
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

AggDataList ValidOp::createEmptyData(const QueryDataType data_type) {
  return CountOp::createEmptyData(data_type);
}

AggDataList ValidOp::createNullData(const QueryDataType data_type) {
  return CountOp::createNullData(data_type);
}

void ValidOp::mergeResults(AggDataList& merged_results,
                           const AggDataList& results_to_merge) {
  CountOp::mergeResults(merged_results, results_to_merge);
}

}  // namespace QueryRenderer
