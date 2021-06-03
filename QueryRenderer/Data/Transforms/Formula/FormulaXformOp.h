#pragma once

#include "QueryRenderer/Data/Transforms/XformOp.h"

namespace QueryRenderer {

class FormulaXformOp : public XformDepOp {
 public:
  FormulaXformOp(const XformShPtr& parent_xform,
                 const std::string& formula_str,
                 const DepOpMap& dependencies);
  ~FormulaXformOp() override {}
  OpType getOpType() const final { return OpType::kFormula; }
  SQLTypeInfo getOutputType() const final;
  gfx::BufferAttrType getOutputBufferAttrType() const final;
  std::string getOpTypeAsStr() const final {
    return to_string(getOpType()) + " - \"" + formula_str_ + "\"";
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

  class Evaluator : public OpEvaluator {
   public:
    Evaluator(const FormulaXformOp* parent_xform_op) : OpEvaluator(parent_xform_op) {}
    OpType getOpType() const final { return OpType::kFormula; }
    static OpEvaluatorShPtr create(const FormulaXformOp* parent_xform_op,
                                   const XformOp::EvaluatedDepOpMap& dependency_results,
                                   const std::string& formula_str);
  };

 private:
  const std::string formula_str_;
  DepOpMap dependencies_;
  DepOpDefsMap dep_defs_;
  mutable gfx::BufferAttrType cached_output_type_;

  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;
  const DepOpMap* getDependencyOps(const std::string* op_type = nullptr) const final {
    return &dependencies_;
  }
  const DepOpDefsMap* getDepOpDefsMap() const final { return &dep_defs_; }
};

template <>
struct OpSelector<OpType::kFormula> {
  using type = FormulaXformOp;
};

}  // namespace QueryRenderer
