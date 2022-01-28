#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/AggXformOp.h"

namespace QueryRenderer {

class AvgOp : public AggDepOp {
 public:
  AvgOp(const XformShPtr& parent_xform,
        const LayoutAttrInfo& input_info,
        const VisitedInputsSetShPtr& visited_inputs)
      : AggDepOp(parent_xform, input_info, visited_inputs, false)
      , dep_outputs(buildDependencyOutputs(input_info)) {
    validateInputs();
    validateInputBuffers();
  }
  ~AvgOp() override = default;
  static OpType operatorType() { return OpType::kAvg; }
  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final;
  gfx::BufferAttrType getOutputBufferAttrType() const final {
    return gfx::getFloatEquivalentType(AggOp::getOutputBufferAttrType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

  class Evaluator : public OpEvaluator {
   public:
    explicit Evaluator(const AvgOp* parent_xform_op) : OpEvaluator(parent_xform_op) {}
    OpType getOpType() const final { return operatorType(); }
    static OpEvaluatorShPtr create(const AvgOp* parent_xform_op,
                                   const XformOp::EvaluatedDepOpMap& dependency_results,
                                   const std::string& count_attr,
                                   const std::string& sum_attr);
  };

 private:
  static DepOpDefsMap buildDependencyOutputs(const LayoutAttrInfo& input_info);
  const DepOpDefsMap dep_outputs;

  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;

  const DepOpMap* getDependencyOps(const std::string* op_type = nullptr) const final;
  const DepOpDefsMap* getDepOpDefsMap() const final { return &dep_outputs; }
};

template <>
struct OpSelector<OpType::kAvg> {
  using type = AvgOp;
};

}  // namespace QueryRenderer
