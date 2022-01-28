#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/AggXformOp.h"

namespace QueryRenderer {

class VarianceOp : public AggDepOp {
 public:
  VarianceOp(const XformShPtr& parent_xform,
             const LayoutAttrInfo& input_info,
             const VisitedInputsSetShPtr& visited_inputs,
             const bool is_pop)
      : AggDepOp(parent_xform, input_info, visited_inputs, false)
      , dep_outputs{buildDependencyOutputs(input_info)}
      , is_pop_{is_pop} {
    validateInputs();
    validateInputBuffers();
  }
  ~VarianceOp() override = default;
  static OpType operatorType(const bool is_pop) {
    return (is_pop ? OpType::kVarianceP : OpType::kVariance);
  }
  OpType getOpType() const override { return operatorType(is_pop_); }
  SQLTypeInfo getOutputType() const final;
  gfx::BufferAttrType getOutputBufferAttrType() const final {
    return gfx::getFloatEquivalentType(AggOp::getOutputBufferAttrType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;
  bool isPopulation() const { return is_pop_; }

  class Evaluator : public OpEvaluator {
   public:
    explicit Evaluator(const VarianceOp* parent_xform_op)
        : OpEvaluator(parent_xform_op), is_pop_{false} {}
    explicit Evaluator(const VarianceOp* parent_xform_op, const bool is_pop)
        : OpEvaluator(parent_xform_op), is_pop_{is_pop} {}
    OpType getOpType() const final { return operatorType(is_pop_); }
    static OpEvaluatorShPtr create(
        const VarianceOp* parent_xform_op,
        const XformOp::EvaluatedDepOpMap& dependency_results,
        const std::string& count_attr,
        const std::string& sqdiff_sum_attr,
        // if true, calculate population variance, otherwise sample variance
        const bool is_pop);

   private:
    const bool is_pop_;
  };

 protected:
  static DepOpDefsMap buildDependencyOutputs(const LayoutAttrInfo& input_info);
  const DepOpDefsMap dep_outputs;

 private:
  const XformOp::EvalResult evaluateOp(
      const std::string& evaluator_name,
      InteropBufferMgr* mapped_buffers,
      const EvaluatedDepOpMap& dependency_results) override;

  const DepOpMap* getDependencyOps(const std::string* op_type = nullptr) const final;
  const DepOpDefsMap* getDepOpDefsMap() const final { return &dep_outputs; }

  const bool is_pop_;
};

template <>
struct OpSelector<OpType::kVariance> {
  using type = VarianceOp;
};

template <>
struct OpSelector<OpType::kVarianceP> {
  using type = VarianceOp;
};

}  // namespace QueryRenderer
