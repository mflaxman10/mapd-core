#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/Ops/QuantileProps.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpInterface.h"

namespace QueryRenderer {

class QuantileOp;

class QuantileOpEvaluator : public BaseThrustOpEvaluator {
 public:
  ~QuantileOpEvaluator() final = default;

  OpType getOpType() const final;
  static AggDataList create(
      const QuantileOp* parent_xform_op,
      Data_Namespace::DataMgr& data_mgr,
      const std::unordered_map<std::string, AggDataList>& dependency_results,
      const std::string& distinct_histogram_attr,
      const QuantileProps& props);

  const QuantileProps& getProps() const { return props_; }

 protected:
  QuantileOpEvaluator(const QuantileOp* parent_xform_op);
  QuantileOpEvaluator(const QuantileOp* parent_xform_op, const QuantileProps& props);

 private:
  const QuantileProps props_;
};

}  // namespace QueryRenderer
