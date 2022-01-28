#include "QueryRenderer/Data/Transforms/Aggregate/Ops/SumOp.h"

#include "QueryRenderer/Data/Transforms/Aggregate/EvaluateUtils.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/SumOpEvaluator.h"

namespace QueryRenderer {

const XformOp::EvalResult SumOp::evaluateOp(const std::string& evaluator_name,
                                            InteropBufferMgr* mapped_buffers,
                                            const EvaluatedDepOpMap& dependency_results) {
  return EvaluateUtils::evaluateThrustOperator(this,
                                               parent_xform_.lock(),
                                               inputs_,
                                               getDataMgr(),
                                               getRenderContextNonConst(),
                                               evaluator_name,
                                               mapped_buffers,
                                               false);
}

}  // namespace QueryRenderer
