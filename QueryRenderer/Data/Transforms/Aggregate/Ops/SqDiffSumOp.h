#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/AggXformOp.h"

namespace QueryRenderer {

class SqDiffSumOpEvaluator;

class SqDiffSumOp : public AggDepOp, public AggOpResultsInterface<SqDiffSumOp> {
 public:
  using Evaluator = SqDiffSumOpEvaluator;
  SqDiffSumOp(const XformShPtr& parent_xform,
              const LayoutAttrInfo& input_info,
              const VisitedInputsSetShPtr& visited_inputs)
      : AggDepOp(parent_xform, input_info, visited_inputs, false) {
    validateInputs();
    validateInputBuffers();
  }
  ~SqDiffSumOp() override = default;
  static OpType operatorType() { return OpType::kSQDiffSum; }
  OpType getOpType() const final { return operatorType(); }
  SQLTypeInfo getOutputType() const final;
  gfx::BufferAttrType getOutputBufferAttrType() const final {
    return gfx::getFloatEquivalentType(AggOp::getOutputBufferAttrType());
  }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

  static AggDataList createEmptyData(const QueryDataType data_type);
  static AggDataList createNullData(const QueryDataType data_type);
  static void mergeResults(AggDataList& merged_result,
                           const AggDataList& result_to_merge);

 private:
  static const DepOpDefsMap dep_outputs;

  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;
  const DepOpMap* getDependencyOps(const std::string* op_type = nullptr) const final;
  const DepOpDefsMap* getDepOpDefsMap() const final { return &dep_outputs; }
};

template <>
struct OpSelector<OpType::kSQDiffSum> {
  using type = SqDiffSumOp;
};

}  // namespace QueryRenderer
