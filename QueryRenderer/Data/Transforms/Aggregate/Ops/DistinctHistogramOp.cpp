#include "QueryRenderer/Data/Transforms/Aggregate/Ops/DistinctHistogramOp.h"

#include "QueryRenderer/Data/Transforms/Aggregate/EvaluateUtils.h"
#include "QueryRenderer/Data/Transforms/Aggregate/ValidateUtils.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/DistinctHistogramOpEvaluator.h"
#include "QueryRenderer/Data/Transforms/BaseXform.h"

namespace QueryRenderer {

void DistinctHistogramOp::validateInputs() const {
  auto const parent_xform = parent_xform_.lock();
  CHECK(parent_xform);
  auto in_data = parent_xform->getInputDataTable();
  CHECK(in_data);
  ValidateUtils::validateNumOrDictEncodedStrInput(in_data, inputs_, this);
}

const XformOp::EvalResult DistinctHistogramOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  auto op_evaluator = std::make_shared<Evaluator>(this, props_);
  return {EvaluateUtils::evaluateThrustOperator(*this,
                                                *op_evaluator,
                                                parent_xform_.lock(),
                                                inputs_,
                                                getDataMgr(),
                                                getRenderContextNonConst(),
                                                evaluator_name,
                                                mapped_buffers,
                                                false),
          op_evaluator};
}

void DistinctHistogramOp::serializePropsFromJSONObj(std::stringstream& ss,
                                                    const JSONLocation& json_loc) {
  Props props(json_loc);
  props.serialize(ss);
}

}  // namespace QueryRenderer
