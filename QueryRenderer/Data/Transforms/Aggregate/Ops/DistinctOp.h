#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/AggXformOp.h"

namespace QueryRenderer {

class DistinctOpEvaluator;

class DistinctOp : public AggOp, public AggOpResultsInterface<DistinctOp> {
 public:
  using Evaluator = DistinctOpEvaluator;
  DistinctOp(const XformShPtr& parent_xform,
             const LayoutAttrInfo& input_info,
             const VisitedInputsSetShPtr& visited_inputs)
      : AggOp(parent_xform, input_info, visited_inputs, true) {
    validateInputs();
    validateInputBuffers();
  }
  ~DistinctOp() override = default;
  static OpType operatorType() { return OpType::kDistinct; }
  OpType getOpType() const final { return operatorType(); }

  static AggDataList createEmptyData(const QueryDataType data_type);
  static AggDataList createNullData(const QueryDataType data_type);
  static AggDataList flattenResults(std::vector<AggDataList>&& evaluator_results);

 private:
  void validateInputs() const final;
  const XformOp::EvalResult evaluateOp(const std::string& evaluator_name,
                                       InteropBufferMgr* mapped_buffers,
                                       const EvaluatedDepOpMap& dependency_results) final;
};

template <>
struct OpSelector<OpType::kDistinct> {
  using type = DistinctOp;
};

}  // namespace QueryRenderer
