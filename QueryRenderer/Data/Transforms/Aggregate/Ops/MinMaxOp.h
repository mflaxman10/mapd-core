#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/AggXformOp.h"

namespace QueryRenderer {

template <typename T>
class MinMaxOpEvaluator;

class MinOp : public AggOp, public AggOpResultsInterface<MinOp> {
 public:
  using Evaluator = MinMaxOpEvaluator<MinOp>;
  MinOp(const XformShPtr& parent_xform,
        const LayoutAttrInfo& input_info,
        const VisitedInputsSetShPtr& visited_inputs)
      : AggOp(parent_xform, input_info, visited_inputs, false) {
    validateInputs();
    validateInputBuffers();
  }
  ~MinOp() override = default;
  static OpType operatorType() { return OpType::kMin; }
  OpType getOpType() const final { return operatorType(); }

  static AggDataList createEmptyData(const QueryDataType data_type);
  static AggDataList createNullData(const QueryDataType data_type);
  static void mergeResults(AggDataList& merged_result,
                           const AggDataList& result_to_merge);

 private:
  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;
};

template <>
struct OpSelector<OpType::kMin> {
  using type = MinOp;
};

class MaxOp : public AggOp, public AggOpResultsInterface<MaxOp> {
 public:
  using Evaluator = MinMaxOpEvaluator<MaxOp>;
  MaxOp(const XformShPtr& parent_xform,
        const LayoutAttrInfo& input_info,
        const VisitedInputsSetShPtr& visited_inputs)
      : AggOp(parent_xform, input_info, visited_inputs, false) {
    validateInputs();
    validateInputBuffers();
  }
  ~MaxOp() override = default;
  static OpType operatorType() { return OpType::kMax; }
  OpType getOpType() const final { return operatorType(); }

  static AggDataList createNullData(const QueryDataType data_type);
  static AggDataList createEmptyData(const QueryDataType data_type);
  static void mergeResults(AggDataList& merged_result,
                           const AggDataList& result_to_merge);

 private:
  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;
};

template <>
struct OpSelector<OpType::kMax> {
  using type = MaxOp;
};

}  // namespace QueryRenderer
