#include "QueryRenderer/Data/Transforms/Aggregate/Ops/MinMaxOp.h"

#include "QueryRenderer/Data/Transforms/Aggregate/EvaluateUtils.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/MinMaxOpEvaluator.h"

namespace QueryRenderer {

const XformOp::EvalResult MinOp::evaluateOp(const std::string& evaluator_name,
                                            InteropBufferMgr* mapped_buffers,
                                            const EvaluatedDepOpMap& dependency_results) {
  return EvaluateUtils::evaluateThrustOperator(this,
                                               parent_xform_.lock(),
                                               inputs_,
                                               getDataMgr(),
                                               getRenderContextNonConst(),
                                               evaluator_name,
                                               mapped_buffers,
                                               true);
}

const XformOp::EvalResult MaxOp::evaluateOp(const std::string& evaluator_name,
                                            InteropBufferMgr* mapped_buffers,
                                            const EvaluatedDepOpMap& dependency_results) {
  return EvaluateUtils::evaluateThrustOperator(this,
                                               parent_xform_.lock(),
                                               inputs_,
                                               getDataMgr(),
                                               getRenderContextNonConst(),
                                               evaluator_name,
                                               mapped_buffers,
                                               true);
}

}  // namespace QueryRenderer
