#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpExecutorImpl.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpExecutorUtils.h"
#include "QueryRenderer/Utils/thrust/ThrustDeviceSystem.h"

namespace QueryRenderer {

constexpr static ThrustDeviceSystem active_device_system =
#ifdef HAVE_CUDA
    ThrustDeviceSystem::kCuda;
#else
    ThrustDeviceSystem::kTbb;
#endif  // HAVE_CUDA

// specialization based on the current active_device_system
template <>
class ThrustOpExecutorImpl<active_device_system> : public ThrustOpExecutorInterface {
 public:
  ThrustOpExecutorImpl(DataMgrThrustContext& thrust_context)
      : ThrustOpExecutorInterface(thrust_context) {}

  ~ThrustOpExecutorImpl() override = default;

  AggDataList executeOp(const CountOpEvaluator& op,
                        const InteropBufferInfo& interop_buffer_info,
                        const LayoutAttrInfo& input_info) final {
    return executeOp(op,
                     ThrustOpExecutorUtils::createThrustOpExecutionState(
                         interop_buffer_info, input_info));
  }

  AggDataList executeOp(const ValidOpEvaluator& op,
                        const InteropBufferInfo& interop_buffer_info,
                        const LayoutAttrInfo& input_info) final {
    return executeOp(op,
                     ThrustOpExecutorUtils::createThrustOpExecutionState(
                         interop_buffer_info, input_info));
  }

  AggDataList executeOp(const MissingOpEvaluator& op,
                        const InteropBufferInfo& interop_buffer_info,
                        const LayoutAttrInfo& input_info) final {
    return executeOp(op,
                     ThrustOpExecutorUtils::createThrustOpExecutionState(
                         interop_buffer_info, input_info));
  }

  AggDataList executeOp(const MinMaxOpEvaluator<MinOp>& op,
                        const InteropBufferInfo& interop_buffer_info,
                        const LayoutAttrInfo& input_info) final {
    return executeOp(op,
                     ThrustOpExecutorUtils::createThrustOpExecutionState(
                         interop_buffer_info, input_info));
  }

  AggDataList executeOp(const MinMaxOpEvaluator<MaxOp>& op,
                        const InteropBufferInfo& interop_buffer_info,
                        const LayoutAttrInfo& input_info) final {
    return executeOp(op,
                     ThrustOpExecutorUtils::createThrustOpExecutionState(
                         interop_buffer_info, input_info));
  }

  AggDataList executeOp(const SumOpEvaluator& op,
                        const InteropBufferInfo& interop_buffer_info,
                        const LayoutAttrInfo& input_info) final {
    return executeOp(op,
                     ThrustOpExecutorUtils::createThrustOpExecutionState(
                         interop_buffer_info, input_info));
  }

  AggDataList executeOp(const SqDiffSumOpEvaluator& op,
                        const InteropBufferInfo& interop_buffer_info,
                        const LayoutAttrInfo& input_info) final {
    return executeOp(op,
                     ThrustOpExecutorUtils::createThrustOpExecutionState(
                         interop_buffer_info, input_info));
  }

  AggDataList executeOp(const DistinctOpEvaluator& op,
                        const InteropBufferInfo& interop_buffer_info,
                        const LayoutAttrInfo& input_info) final {
    return executeOp(op,
                     ThrustOpExecutorUtils::createThrustOpExecutionState(
                         interop_buffer_info, input_info));
  }

  AggDataList executeOp(const DistinctHistogramOpEvaluator& op,
                        const InteropBufferInfo& interop_buffer_info,
                        const LayoutAttrInfo& input_info) final {
    return executeOp(op,
                     ThrustOpExecutorUtils::createThrustOpExecutionState(
                         interop_buffer_info, input_info));
  }

  AggDataList executeOp(const QuantileOpEvaluator& op,
                        const AggDataList& distinct_histogram_results) final;

  AggDataList executeOp(const TopBottomKOpEvaluator& op,
                        const OpEvaluatorShPtr& dependency_results) final;

 private:
  AggDataList executeOp(const CountOpEvaluator& op, ThrustOpExecutionState state);
  AggDataList executeOp(const ValidOpEvaluator& op, ThrustOpExecutionState state);
  AggDataList executeOp(const MissingOpEvaluator& op, ThrustOpExecutionState state);
  AggDataList executeOp(const MinMaxOpEvaluator<MinOp>& op, ThrustOpExecutionState state);
  AggDataList executeOp(const MinMaxOpEvaluator<MaxOp>& op, ThrustOpExecutionState state);
  AggDataList executeOp(const SumOpEvaluator& op, ThrustOpExecutionState state);
  AggDataList executeOp(const SqDiffSumOpEvaluator& op, ThrustOpExecutionState state);
  AggDataList executeOp(const DistinctOpEvaluator& op, ThrustOpExecutionState state);
  AggDataList executeOp(const DistinctHistogramOpEvaluator& op,
                        ThrustOpExecutionState state);
};

}  // namespace QueryRenderer
