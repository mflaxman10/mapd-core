#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/Ops/QuantileProps.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpEvaluator.h"

namespace QueryRenderer {

class QuantileOp;

class QuantileOpEvaluator : public ThrustDepResultOpEvaluator {
 public:
  OpType getOpType() const final;
  static OpEvaluatorShPtr create(
      const QuantileOp* parent_xform_op,
      Data_Namespace::DataMgr& data_mgr,
      const std::unordered_map<std::string, OpEvaluatorShPtr>& dependency_results,
      const std::string& distinct_histogram_attr,
      const QuantileProps& props);

  void initWithEmptyData(const QueryDataType data_type) final;
  void initWithNullData(const QueryDataType data_type) final;

 protected:
  QuantileOpEvaluator(const QuantileOp* parent_xform_op);
  QuantileOpEvaluator(const QuantileOp* parent_xform_op, const QuantileProps& props);

 private:
  const QuantileProps props_;

  AggDataList runOpFromHistogramResults(
      DataMgrThrustContext& thrust_context,
      const std::vector<std::shared_ptr<AnyDataType>>& distinct_histogram_results);
};

}  // namespace QueryRenderer
