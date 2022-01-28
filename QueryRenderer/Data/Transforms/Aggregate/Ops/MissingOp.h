#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/AggXformOp.h"

namespace QueryRenderer {

class MissingOpEvaluator;

/********************** MISSING operator **********************/
class MissingOp : public AggOp {
 public:
  using Evaluator = MissingOpEvaluator;
  MissingOp(const XformShPtr& parent_xform,
            const LayoutAttrInfo& input_info,
            const VisitedInputsSetShPtr& visited_inputs)
      : AggOp(parent_xform, input_info, visited_inputs, false) {
    validateInputs();
    validateInputBuffers();
  }
  ~MissingOp() override = default;
  static OpType operatorType() { return OpType::kCountMissing; }
  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final { return SQLTypeInfo(kINT, true); }
  gfx::BufferAttrType getOutputBufferAttrType() const final {
    return gfx::BufferAttrType::kUint;
  }

 private:
  void validateInputs() const final;
  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;
};

template <>
struct OpSelector<OpType::kCountMissing> {
  using type = MissingOp;
};

}  // namespace QueryRenderer
