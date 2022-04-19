#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpEvaluator.h"

namespace QueryRenderer {

class MinOp;
class MaxOp;

template <typename AggOp>
class MinMaxOpEvaluator : public ThrustOpEvaluator {
 public:
  MinMaxOpEvaluator(const AggOp* parent_xform_op) : ThrustOpEvaluator(parent_xform_op) {}

  OpType getOpType() const final { return AggOp::operatorType(); }
  void mergeResults(const AggDataList& results) final { UNREACHABLE(); }

  void initWithNullData(const QueryDataType data_type) override {
    results_ = createSingularNullFromType(data_type);
  }

  void initWithEmptyData(const QueryDataType data_type) override {
    initWithNullData(data_type);
  }

 private:
  AggDataList runOp(
      DataMgrThrustContext& thrust_context,
      const InteropBufferInfo& interop_buffer_info,
      const LayoutAttrInfo& input_info,
      const QueryDataType column_data_type,
      const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col) final {
    UNREACHABLE();  // A specialization override is required
    return {};
  }

  void validateResults() const final { UNREACHABLE(); }
};

// min operator specializations
template <>
void MinMaxOpEvaluator<MinOp>::mergeResults(const AggDataList& results);

template <>
void MinMaxOpEvaluator<MinOp>::validateResults() const;

template <>
AggDataList MinMaxOpEvaluator<MinOp>::runOp(
    DataMgrThrustContext& thrust_context,
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col);

// max operator specializations
template <>
void MinMaxOpEvaluator<MaxOp>::mergeResults(const AggDataList& results);

template <>
void MinMaxOpEvaluator<MaxOp>::validateResults() const;

template <>
AggDataList MinMaxOpEvaluator<MaxOp>::runOp(
    DataMgrThrustContext& thrust_context,
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col);

}  // namespace QueryRenderer
