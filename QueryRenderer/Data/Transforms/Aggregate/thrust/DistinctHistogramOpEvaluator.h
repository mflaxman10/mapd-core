#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/Ops/DistinctHistogramProps.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpEvaluator.h"

namespace QueryRenderer {

class DistinctHistogramOp;

class DistinctHistogramOpEvaluator : public ThrustOpEvaluator {
 public:
  DistinctHistogramOpEvaluator(const DistinctHistogramOp* parent_xform_op);
  DistinctHistogramOpEvaluator(const DistinctHistogramOp* parent_xform_op,
                               const DistinctHistogramProps& props);
  DistinctHistogramOpEvaluator(const DistinctHistogramOp* parent_xform_op,
                               const std::vector<AnyDataType>& deserialized_props);

  OpType getOpType() const final;
  static OpEvaluatorShPtr mergeEvaluators(std::vector<OpEvaluatorShPtr>& evaluator_data);
  static void validateData(const AggDataList& data);

 private:
  void runOp(const InteropBufferInfo& interop_buffer_info,
             const LayoutAttrInfo& input_info,
             const QueryDataType column_data_type,
             const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col) final;

  void initWithEmptyData(const QueryDataType data_type) final;
  void initWithNullData(const QueryDataType data_type) final;

  const DistinctHistogramProps props_;

  friend class OpEvaluator;
  friend class ThrustOpEvaluator;
};

}  // namespace QueryRenderer
