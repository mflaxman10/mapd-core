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
  void merge(const OpEvaluator& op) final {}
  static void validateData(const AggDataList& data) {}

 private:
  void runOp(const InteropBufferInfo& interop_buffer_info,
             const LayoutAttrInfo& input_info,
             const QueryDataType column_data_type,
             const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col) final {
    CHECK(false);  // A specialization override is required
  }

  void initWithNullData(const QueryDataType data_type) override {
    results_ = createSingularNullFromType(data_type);
  }

  void initWithEmptyData(const QueryDataType data_type) override {
    initWithNullData(data_type);
  }

  friend class OpEvaluator;
  friend class ThrustOpEvaluator;
};

// min operator specializations
template <>
void MinMaxOpEvaluator<MinOp>::merge(const OpEvaluator& op);

template <>
void MinMaxOpEvaluator<MinOp>::validateData(const AggDataList& data);

template <>
void MinMaxOpEvaluator<MinOp>::runOp(
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col);

// max operator specializations
template <>
void MinMaxOpEvaluator<MaxOp>::merge(const OpEvaluator& op);

template <>
void MinMaxOpEvaluator<MaxOp>::validateData(const AggDataList& data);

template <>
void MinMaxOpEvaluator<MaxOp>::runOp(
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col);

}  // namespace QueryRenderer
