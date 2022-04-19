#pragma once

#include <thrust/system/system_error.h>

#include "QueryRenderer/Data/Transforms/OpEvaluator.h"
#include "QueryRenderer/Interop/InteropBufferInfo.h"
#include "QueryRenderer/Utils/AnyDataType.h"
#include "QueryRenderer/Utils/thrust/ThrustExecutionContext.h"

namespace QueryRenderer {

template <typename T, int NUM_ELEMS>
class ThrustBufferColumn;

struct ThrustOpEvaluatorUtils {
  static void checkSingleValueResults(const AggDataList& results);
  static void checkSingleValueResultsForMerge(const AggDataList& results1,
                                              const AggDataList& results2);
  static AggDataList createEmptyVectorType(const QueryDataType data_type);
};

class BaseThrustOpEvaluator : public OpEvaluator {
 public:
  ~BaseThrustOpEvaluator() override = default;

  virtual void initWithEmptyData(const QueryDataType data_type) = 0;
  virtual void initWithNullData(const QueryDataType data_type) = 0;

 protected:
  BaseThrustOpEvaluator(const XformOp* parent_xform_op);

  template <template <typename, int> class Functor, typename... Targs>
  AggDataList runMultiTypeOp(DataMgrThrustContext& thrust_context,
                             const QueryDataType column_data_type,
                             Targs&&... Fargs) {
    switch (column_data_type) {
      case QueryDataType::INT:
        return Functor<QueryDataTypeSelector<QueryDataType::INT>::type, 1>::eval(
            thrust_context, Fargs...);
        break;
      case QueryDataType::UINT:
        return Functor<QueryDataTypeSelector<QueryDataType::UINT>::type, 1>::eval(
            thrust_context, Fargs...);
        break;
      case QueryDataType::FLOAT:
        return Functor<QueryDataTypeSelector<QueryDataType::FLOAT>::type, 1>::eval(
            thrust_context, Fargs...);
        break;
      case QueryDataType::DOUBLE:
        return Functor<QueryDataTypeSelector<QueryDataType::DOUBLE>::type, 1>::eval(
            thrust_context, Fargs...);
        break;
      case QueryDataType::UINT64:
        return Functor<QueryDataTypeSelector<QueryDataType::UINT64>::type, 1>::eval(
            thrust_context, Fargs...);
        break;
      case QueryDataType::INT64:
        return Functor<QueryDataTypeSelector<QueryDataType::INT64>::type, 1>::eval(
            thrust_context, Fargs...);
        break;
      default:
        throw std::runtime_error(
            "Cannot run a valid thrust aggregation on data of type " +
            to_string(column_data_type));
    }
  }

  static AggDataList createSingularNullFromType(const QueryDataType data_type);
  static AggDataList createSingularValueFromType(const QueryDataType data_type);

  std::unique_ptr<DataMgrThrustContext> execution_context_;
};

class ThrustOpEvaluator : public BaseThrustOpEvaluator {
 public:
  ~ThrustOpEvaluator() override = default;

  static AggDataList runOp(DataMgrThrustContext& thrust_context,
                           ThrustOpEvaluator& op_evaluator,
                           InteropBufferInfo interop_buffer_info,
                           const LayoutAttrInfo& input_info);

 protected:
  ThrustOpEvaluator(const XformOp* parent_xform_op);

  template <template <typename, int> class Functor, typename... Targs>
  AggDataList runMultiTypeOp(
      DataMgrThrustContext& thrust_context,
      const QueryDataType column_data_type,
      const InteropBufferInfo& interop_buffer_info,
      const LayoutAttrInfo& input_info,
      const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col,
      Targs&&... Fargs) {
    return BaseThrustOpEvaluator::runMultiTypeOp<Functor>(thrust_context,
                                                          column_data_type,
                                                          interop_buffer_info,
                                                          input_info,
                                                          key_col,
                                                          Fargs...);
  }

 private:
  virtual AggDataList runOp(
      DataMgrThrustContext& thrust_context,
      const InteropBufferInfo& interop_buffer_info,
      const LayoutAttrInfo& input_info,
      const QueryDataType column_data_type,
      const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col) = 0;
};

/*
 * class: ThrustDepResultOpEvaluator:
 * Used for running thrust operations against dependency results.
 * Dependency results would've already been reduced from potentially multi-gpus.
 * So this class would be used to run thrust operations against cpu-bound dependency
 * results.
 */
class ThrustDepResultOpEvaluator : public BaseThrustOpEvaluator {
 public:
  ~ThrustDepResultOpEvaluator() override = default;

  virtual AggDataList runOpFromDepResults(DataMgrThrustContext& thrust_context,
                                          const OpEvaluatorShPtr& dep_op);

 protected:
  ThrustDepResultOpEvaluator(const XformOp* parent_xform_op);
};

// Base class for count operators (count/valid/missing)
class ThrustCountOpEvaluator : public ThrustOpEvaluator {
 public:
  ~ThrustCountOpEvaluator() override = default;

  void mergeResults(const AggDataList& results) final;

  void initWithEmptyData(const QueryDataType data_type) override;
  void initWithNullData(const QueryDataType data_type) override;

 protected:
  ThrustCountOpEvaluator(const XformOp* parent_xform_op);

 private:
  void validateResults() const final;
};

// Base class for sum operators (sum/sqdiffsum)
class ThrustSumOpEvaluator : public ThrustCountOpEvaluator {
 public:
  ~ThrustSumOpEvaluator() override = default;

  void initWithEmptyData(const QueryDataType data_type) override;
  void initWithNullData(const QueryDataType data_type) override;

 protected:
  ThrustSumOpEvaluator(const XformOp* parent_xform_op);
};

}  // namespace QueryRenderer
