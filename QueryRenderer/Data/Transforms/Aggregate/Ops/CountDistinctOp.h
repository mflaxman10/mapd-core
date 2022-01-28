#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/AggXformOp.h"

namespace QueryRenderer {

class CountDistinctOp : public AggDepOp {
 public:
  CountDistinctOp(const XformShPtr& parent_xform,
                  const LayoutAttrInfo& input_info,
                  const VisitedInputsSetShPtr& visited_inputs)
      : AggDepOp(parent_xform, input_info, visited_inputs, false) {
    validateInputs();
    validateInputBuffers();
  }
  ~CountDistinctOp() override = default;
  static OpType operatorType() { return OpType::kCountDistinct; }

  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final { return SQLTypeInfo(kINT, true); }
  gfx::BufferAttrType getOutputBufferAttrType() const final {
    return gfx::BufferAttrType::kUint;
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

  class Evaluator : public OpEvaluator {
   public:
    explicit Evaluator(const CountDistinctOp* parent_xform_op)
        : OpEvaluator(parent_xform_op) {}
    OpType getOpType() const final { return operatorType(); }
    static OpEvaluatorShPtr create(const CountDistinctOp* parent_xform_op,
                                   const XformOp::EvaluatedDepOpMap& dependency_results,
                                   const std::string& distinct_attr);
  };

 private:
  static const DepOpDefsMap dep_outputs;

  void validateInputs() const final;
  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;

  const DepOpMap* getDependencyOps(const std::string* op_type = nullptr) const final;
  const DepOpDefsMap* getDepOpDefsMap() const final { return &dep_outputs; }
};

template <>
struct OpSelector<OpType::kCountDistinct> {
  using type = CountDistinctOp;
};

}  // namespace QueryRenderer
