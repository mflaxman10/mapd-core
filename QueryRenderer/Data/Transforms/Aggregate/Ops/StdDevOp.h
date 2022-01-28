#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/AggXformOp.h"

namespace QueryRenderer {

class StdDevOp : public AggDepOp {
 public:
  StdDevOp(const XformShPtr& parent_xform,
           const LayoutAttrInfo& input_info,
           const VisitedInputsSetShPtr& visited_inputs,
           const bool is_pop)
      : AggDepOp(parent_xform, input_info, visited_inputs, false), is_pop_{is_pop} {
    validateInputs();
    validateInputBuffers();
  }
  ~StdDevOp() override = default;
  static OpType operatorType(const bool is_pop) {
    return (is_pop ? OpType::kStdDevP : OpType::kStdDev);
  }
  OpType getOpType() const override { return operatorType(is_pop_); }
  SQLTypeInfo getOutputType() const final;
  gfx::BufferAttrType getOutputBufferAttrType() const final {
    return gfx::getFloatEquivalentType(AggOp::getOutputBufferAttrType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const override;
  void setDependency(const XformOpShPtr& op) override;

  class Evaluator : public OpEvaluator {
   public:
    explicit Evaluator(const StdDevOp* parent_xform_op)
        : OpEvaluator(parent_xform_op), is_pop_{false} {}
    explicit Evaluator(const StdDevOp* parent_xform_op, const bool is_pop)
        : OpEvaluator(parent_xform_op), is_pop_{is_pop} {}
    OpType getOpType() const final { return operatorType(is_pop_); }
    static OpEvaluatorShPtr create(const StdDevOp* op,
                                   const XformOp::EvaluatedDepOpMap& dependency_results,
                                   const std::string& variance_attr,
                                   const bool is_pop);

   private:
    const bool is_pop_;
  };

 private:
  static const DepOpDefsMap dep_outputs;

  const XformOp::EvalResult evaluateOp(
      const std::string& evaluator_name,
      InteropBufferMgr* mapped_buffers,
      const EvaluatedDepOpMap& dependency_results) override;

  const DepOpMap* getDependencyOps(const std::string* op_type = nullptr) const override;
  const DepOpDefsMap* getDepOpDefsMap() const override { return &dep_outputs; }

  const bool is_pop_;
};

template <>
struct OpSelector<OpType::kStdDev> {
  using type = StdDevOp;
};

template <>
struct OpSelector<OpType::kStdDevP> {
  using type = StdDevOp;
};

}  // namespace QueryRenderer
