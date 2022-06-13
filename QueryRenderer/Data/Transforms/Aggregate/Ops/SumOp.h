#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/AggXformOp.h"

namespace QueryRenderer {

class SumOpEvaluator;

class SumOp : public AggOp, public AggOpResultsInterface<SumOp> {
 public:
  using Evaluator = SumOpEvaluator;
  SumOp(const XformShPtr& parent_xform,
        const LayoutAttrInfo& input_info,
        const VisitedInputsSetShPtr& visited_inputs)
      : AggOp(parent_xform, input_info, visited_inputs, false) {
    validateInputs();
    validateInputBuffers();
  }
  ~SumOp() override = default;
  static OpType operatorType() { return OpType::kSum; }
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
struct OpSelector<OpType::kSum> {
  using type = SumOp;
};

}  // namespace QueryRenderer
