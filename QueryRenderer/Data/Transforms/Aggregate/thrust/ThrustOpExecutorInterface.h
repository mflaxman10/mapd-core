#pragma once

#include "QueryRenderer/Data/Transforms/Types.h"
#include "QueryRenderer/Interface/AggDataTypes.h"
#include "QueryRenderer/Interop/InteropBufferInfo.h"
#include "QueryRenderer/Interop/LayoutAttrInfo.h"
#include "QueryRenderer/Utils/thrust/ThrustExecutionContext.h"

namespace QueryRenderer {

class CountOpEvaluator;
class ValidOpEvaluator;
class MissingOpEvaluator;
class SumOpEvaluator;
class SqDiffSumOpEvaluator;
class DistinctOpEvaluator;
class DistinctHistogramOpEvaluator;
class QuantileOpEvaluator;
class TopBottomKOpEvaluator;

template <typename AggOp>
class MinMaxOpEvaluator;

class MinOp;
class MaxOp;

class ThrustOpExecutorInterface {
 public:
  ThrustOpExecutorInterface(DataMgrThrustContext& thrust_context)
      : thrust_context_(thrust_context) {}

  virtual ~ThrustOpExecutorInterface() = default;

  virtual AggDataList executeOp(const CountOpEvaluator& op,
                                const InteropBufferInfo& interop_buffer_info,
                                const LayoutAttrInfo& input_info) = 0;

  virtual AggDataList executeOp(const ValidOpEvaluator& op,
                                const InteropBufferInfo& interop_buffer_info,
                                const LayoutAttrInfo& input_info) = 0;

  virtual AggDataList executeOp(const MissingOpEvaluator& op,
                                const InteropBufferInfo& interop_buffer_info,
                                const LayoutAttrInfo& input_info) = 0;

  virtual AggDataList executeOp(const MinMaxOpEvaluator<MinOp>& op,
                                const InteropBufferInfo& interop_buffer_info,
                                const LayoutAttrInfo& input_info) = 0;

  virtual AggDataList executeOp(const MinMaxOpEvaluator<MaxOp>& op,
                                const InteropBufferInfo& interop_buffer_info,
                                const LayoutAttrInfo& input_info) = 0;

  virtual AggDataList executeOp(const SumOpEvaluator& op,
                                const InteropBufferInfo& interop_buffer_info,
                                const LayoutAttrInfo& input_info) = 0;

  virtual AggDataList executeOp(const SqDiffSumOpEvaluator& op,
                                const InteropBufferInfo& interop_buffer_info,
                                const LayoutAttrInfo& input_info) = 0;

  virtual AggDataList executeOp(const DistinctOpEvaluator& op,
                                const InteropBufferInfo& interop_buffer_info,
                                const LayoutAttrInfo& input_info) = 0;

  virtual AggDataList executeOp(const DistinctHistogramOpEvaluator& op,
                                const InteropBufferInfo& interop_buffer_info,
                                const LayoutAttrInfo& input_info) = 0;

  virtual AggDataList executeOp(const QuantileOpEvaluator& op,
                                const AggDataList& distinct_histogram_results) = 0;

  virtual AggDataList executeOp(const TopBottomKOpEvaluator& op,
                                const OpEvaluatorShPtr& dependency_results) = 0;

 protected:
  DataMgrThrustContext& thrust_context_;
};

}  // namespace QueryRenderer
