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

 protected:
  BaseThrustOpEvaluator(const XformOp* parent_xform_op);

  void setExecutionContext(std::unique_ptr<DataMgrThrustContext> execution_context) {
    CHECK(!execution_context_);
    execution_context_ = std::move(execution_context);
  }

  DataMgrThrustContext& getExecutionContext() {
    CHECK(execution_context_);
    return *execution_context_;
  }

  template <template <typename, int> class Functor, typename... Targs>
  void runMultiTypeOp(const QueryDataType column_data_type, Targs&&... Fargs) {
    switch (column_data_type) {
      case QueryDataType::INT:
        results_ = Functor<QueryDataTypeSelector<QueryDataType::INT>::type, 1>::eval(
            getExecutionContext(), Fargs...);
        break;
      case QueryDataType::UINT:
        results_ = Functor<QueryDataTypeSelector<QueryDataType::UINT>::type, 1>::eval(
            getExecutionContext(), Fargs...);
        break;
      case QueryDataType::FLOAT:
        results_ = Functor<QueryDataTypeSelector<QueryDataType::FLOAT>::type, 1>::eval(
            getExecutionContext(), Fargs...);
        break;
      case QueryDataType::DOUBLE:
        results_ = Functor<QueryDataTypeSelector<QueryDataType::DOUBLE>::type, 1>::eval(
            getExecutionContext(), Fargs...);
        break;
      case QueryDataType::UINT64:
        results_ = Functor<QueryDataTypeSelector<QueryDataType::UINT64>::type, 1>::eval(
            getExecutionContext(), Fargs...);
        break;
      case QueryDataType::INT64:
        results_ = Functor<QueryDataTypeSelector<QueryDataType::INT64>::type, 1>::eval(
            getExecutionContext(), Fargs...);
        break;
      default:
        throw std::runtime_error(
            "Cannot run a valid thrust aggregation on data of type " +
            to_string(column_data_type));
    }
  }

  static AggDataList createSingularNullFromType(const QueryDataType data_type);
  static AggDataList createSingularValueFromType(const QueryDataType data_type);

  virtual void initWithNullData(const QueryDataType data_type) = 0;

  std::unique_ptr<DataMgrThrustContext> execution_context_;

 private:
  virtual void initWithEmptyData(const QueryDataType data_type) = 0;

  friend class OpEvaluator;
};

class ThrustOpEvaluator : public BaseThrustOpEvaluator {
 public:
  ~ThrustOpEvaluator() override = default;

  template <class XformOpClass, typename... Targs>
  static OpEvaluatorShPtr createEvaluator(
      const XformOpClass* parent_xform_op,
      std::unique_ptr<DataMgrThrustContext> execution_context,
      const InteropBufferInfo& interop_buffer_info,
      const LayoutAttrInfo& input_info,
      Targs&&... Fargs) {
    std::shared_ptr<ThrustOpEvaluator> op(
        new typename XformOpClass::Evaluator(parent_xform_op, Fargs...));
    op->setExecutionContext(std::move(execution_context));
    runOp(op, interop_buffer_info, input_info);
    return op;
  }

 protected:
  ThrustOpEvaluator(const XformOp* parent_xform_op);

  static void runOp(std::shared_ptr<ThrustOpEvaluator>& op_evaluator,
                    InteropBufferInfo interop_buffer_info,
                    const LayoutAttrInfo& input_info);

  template <template <typename, int> class Functor, typename... Targs>
  void runMultiTypeOp(const QueryDataType column_data_type,
                      const InteropBufferInfo& interop_buffer_info,
                      const LayoutAttrInfo& input_info,
                      const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col,
                      Targs&&... Fargs) {
    BaseThrustOpEvaluator::runMultiTypeOp<Functor>(
        column_data_type, interop_buffer_info, input_info, key_col, Fargs...);
  }

 private:
  virtual void runOp(const InteropBufferInfo& interop_buffer_info,
                     const LayoutAttrInfo& input_info,
                     const QueryDataType column_data_type,
                     const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col);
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

  template <class XformOpClass, typename... Targs>
  static OpEvaluatorShPtr createEvaluator(
      const XformOpClass* parent_xform_op,
      const OpEvaluatorShPtr& dep_op,
      std::unique_ptr<DataMgrThrustContext> execution_context,
      Targs&&... Fargs) {
    std::shared_ptr<ThrustDepResultOpEvaluator> op(
        new typename XformOpClass::Evaluator(parent_xform_op, Fargs...));
    op->setExecutionContext(std::move(execution_context));
    try {
      op->runOpFromDepResults(dep_op);
    } catch (std::bad_alloc& err) {
      throw gfx::OutOfGpuMemoryError(err.what());
    } catch (::thrust::system_error& err) {
      throw std::runtime_error(err.what());
    }
    return op;
  }

 protected:
  ThrustDepResultOpEvaluator(const XformOp* parent_xform_op);

 private:
  virtual void runOpFromDepResults(const OpEvaluatorShPtr& dep_op);
};

// Base class for count operators (count/valid/missing)
class ThrustCountOpEvaluator : public ThrustOpEvaluator {
 public:
  ~ThrustCountOpEvaluator() override = default;

  void merge(const OpEvaluator& op) final;
  static void validateData(const AggDataList& data);

 protected:
  ThrustCountOpEvaluator(const XformOp* parent_xform_op);

  void initWithNullData(const QueryDataType data_type) override;

 private:
  void initWithEmptyData(const QueryDataType data_type) override;

  friend class OpEvaluator;
  friend class ThrustOpEvaluator;
};

// Base class for sum operators (sum/sqdiffsum)
class ThrustSumOpEvaluator : public ThrustCountOpEvaluator {
 public:
  ~ThrustSumOpEvaluator() override = default;

 protected:
  ThrustSumOpEvaluator(const XformOp* parent_xform_op);

  void initWithNullData(const QueryDataType data_type) override;

 private:
  void initWithEmptyData(const QueryDataType data_type) override;

  friend class OpEvaluator;
  friend class ThrustOpEvaluator;
};

}  // namespace QueryRenderer
