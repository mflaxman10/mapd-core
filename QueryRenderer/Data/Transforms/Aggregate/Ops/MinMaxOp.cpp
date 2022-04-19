#include "QueryRenderer/Data/Transforms/Aggregate/Ops/MinMaxOp.h"

#include "QueryRenderer/Data/Transforms/Aggregate/EvaluateUtils.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/MinMaxOpEvaluator.h"

namespace QueryRenderer {

const XformOp::EvalResult MinOp::evaluateOp(const std::string& evaluator_name,
                                            InteropBufferMgr* mapped_buffers,
                                            const EvaluatedDepOpMap& dependency_results) {
  auto op_evaluator = std::make_shared<Evaluator>(this);
  return {EvaluateUtils::evaluateThrustOperator(*this,
                                                *op_evaluator,
                                                parent_xform_.lock(),
                                                inputs_,
                                                getDataMgr(),
                                                getRenderContextNonConst(),
                                                evaluator_name,
                                                mapped_buffers,
                                                true),
          op_evaluator};
}

const XformOp::EvalResult MaxOp::evaluateOp(const std::string& evaluator_name,
                                            InteropBufferMgr* mapped_buffers,
                                            const EvaluatedDepOpMap& dependency_results) {
  auto op_evaluator = std::make_shared<Evaluator>(this);
  return {EvaluateUtils::evaluateThrustOperator(*this,
                                                *op_evaluator,
                                                parent_xform_.lock(),
                                                inputs_,
                                                getDataMgr(),
                                                getRenderContextNonConst(),
                                                evaluator_name,
                                                mapped_buffers,
                                                true),
          op_evaluator};
}

}  // namespace QueryRenderer
