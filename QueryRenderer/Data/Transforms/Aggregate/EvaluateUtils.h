#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/AggXformOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpInterface.h"
#include "QueryRenderer/QueryRendererContext.h"

namespace QueryRenderer {

struct EvaluateUtils {
  static XformOp::EvalResult evaluateThrustOperatorFromDepResults(
      const AggOp& agg_op,
      ThrustDepOpEvaluatorInterface& op_eval,
      const XformShPtr& parent_xform,
      const LayoutAttrInfoSet& inputs,
      Data_Namespace::DataMgr& data_mgr,
      QueryRendererContext& ctx,
      const std::string& evaluator_name,
      const bool must_have_data,
      const AggDataList& dependency_op_results);

  static XformOp::EvalResult evaluateThrustOperator(const AggOp& agg_op,
                                                    ThrustOpEvaluatorInterface& op_eval,
                                                    const XformShPtr& parent_xform,
                                                    const LayoutAttrInfoSet& inputs,
                                                    Data_Namespace::DataMgr& data_mgr,
                                                    QueryRendererContext& ctx,
                                                    const std::string& evaluator_name,
                                                    InteropBufferMgr* mapped_buffers,
                                                    const bool must_have_data);

  static AggDataList mergeOpResults(const OpType op_type,
                                    std::vector<AggDataList>&& results_to_merge);
};

}  // namespace QueryRenderer
