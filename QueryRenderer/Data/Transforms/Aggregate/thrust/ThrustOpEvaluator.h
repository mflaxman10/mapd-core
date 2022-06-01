#pragma once

#include <thrust/system/system_error.h>

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpExecutor.h"
#include "QueryRenderer/Data/Transforms/OpEvaluator.h"
#include "QueryRenderer/Interop/InteropBufferInfo.h"
#include "QueryRenderer/Utils/AnyDataType.h"
#include "QueryRenderer/Utils/TypeUtils.h"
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
  virtual ~BaseThrustOpEvaluator() override = default;

  virtual void initWithEmptyData(const QueryDataType data_type) = 0;
  virtual void initWithNullData(const QueryDataType data_type) = 0;

 protected:
  BaseThrustOpEvaluator(const XformOp* parent_xform_op);

  static AggDataList createSingularNullFromType(const QueryDataType data_type);
  static AggDataList createSingularValueFromType(const QueryDataType data_type);

  std::unique_ptr<DataMgrThrustContext> execution_context_;
};

class ThrustOpEvaluatorInterface : public BaseThrustOpEvaluator {
 public:
  virtual ~ThrustOpEvaluatorInterface() = default;

  virtual AggDataList executeOp(ThrustOpExecutor& executor,
                                const InteropBufferInfo& interop_buffer_info,
                                const LayoutAttrInfo& input_info) const = 0;

 protected:
  ThrustOpEvaluatorInterface(const XformOp* parent_xform_op)
      : BaseThrustOpEvaluator(parent_xform_op) {}
};

class ThrustDepOpEvaluatorInterface : public BaseThrustOpEvaluator {
 public:
  virtual ~ThrustDepOpEvaluatorInterface() = default;

  virtual AggDataList executeDepOp(ThrustOpExecutor& executor,
                                   const OpEvaluatorShPtr& dependency_results) const = 0;

 protected:
  ThrustDepOpEvaluatorInterface(const XformOp* parent_xform_op)
      : BaseThrustOpEvaluator(parent_xform_op) {}
};

template <typename Derived>
class ThrustOpEvaluator : public ThrustOpEvaluatorInterface {
 public:
  virtual ~ThrustOpEvaluator() override = default;

  AggDataList executeOp(ThrustOpExecutor& executor,
                        const InteropBufferInfo& interop_buffer_info,
                        const LayoutAttrInfo& input_info) const final {
    try {
      return executor.executeOp(
          static_cast<const Derived&>(*this), interop_buffer_info, input_info);
    } catch (std::bad_alloc& err) {
      throw gfx::OutOfGpuMemoryError(err.what());
    } catch (::thrust::system_error& err) {
      throw std::runtime_error(err.what());
    }
  }

 protected:
  ThrustOpEvaluator(const XformOp* parent_xform_op)
      : ThrustOpEvaluatorInterface(parent_xform_op) {}
};

/*
 * class: ThrustDepOpEvaluator:
 * Used for running thrust operations against dependency results.
 * Dependency results would've already been reduced from potentially multi-gpus.
 * So this class would be used to run thrust operations against cpu-bound dependency
 * results.
 */
template <typename Derived>
class ThrustDepOpEvaluator : public ThrustDepOpEvaluatorInterface {
 public:
  virtual ~ThrustDepOpEvaluator() override = default;

  AggDataList executeDepOp(ThrustOpExecutor& executor,
                           const OpEvaluatorShPtr& dependency_results) const final {
    try {
      return executor.executeOp(static_cast<const Derived&>(*this), dependency_results);
    } catch (std::bad_alloc& err) {
      throw gfx::OutOfGpuMemoryError(err.what());
    } catch (::thrust::system_error& err) {
      throw std::runtime_error(err.what());
    }
  }

 protected:
  ThrustDepOpEvaluator(const XformOp* parent_xform_op);
};

// Base class for count operators (count/valid/missing)
template <typename Derived>
class ThrustCountOpEvaluator : public ThrustOpEvaluator<Derived> {
 public:
  virtual ~ThrustCountOpEvaluator() override = default;

  void mergeResults(const AggDataList& results) final {
    ThrustOpEvaluatorUtils::checkSingleValueResultsForMerge(this->results_, results);
    *(this->results_[0]) += *(results[0]);
  }

  void initWithEmptyData(const QueryDataType data_type) final {
    if constexpr (std::is_same_v<Derived, SumOpEvaluator>) {
      this->results_ = BaseThrustOpEvaluator::createSingularValueFromType(data_type);
    } else if constexpr (std::is_same_v<Derived, SqDiffSumOpEvaluator>) {
      this->results_ = BaseThrustOpEvaluator::createSingularValueFromType(
          getFloatEquivalentType(data_type));
    } else {
      static_assert(std::is_same_v<Derived, CountOpEvaluator> ||
                    std::is_same_v<Derived, ValidOpEvaluator> ||
                    std::is_same_v<Derived, MissingOpEvaluator>);
      this->results_ = {std::make_shared<AnyDataType>(QueryDataType::UINT, uint32_t(0))};
    }
  }

  void initWithNullData(const QueryDataType data_type) final {
    if constexpr (std::is_same_v<Derived, SumOpEvaluator>) {
      this->results_ = BaseThrustOpEvaluator::createSingularNullFromType(data_type);
    } else if constexpr (std::is_same_v<Derived, SqDiffSumOpEvaluator>) {
      this->results_ = BaseThrustOpEvaluator::createSingularNullFromType(
          getFloatEquivalentType(data_type));
    } else {
      static_assert(std::is_same_v<Derived, CountOpEvaluator> ||
                    std::is_same_v<Derived, ValidOpEvaluator> ||
                    std::is_same_v<Derived, MissingOpEvaluator>);
      initWithEmptyData(data_type);
    }
  }

 protected:
  ThrustCountOpEvaluator(const XformOp* parent_xform_op)
      : ThrustOpEvaluator<Derived>(parent_xform_op) {}

 private:
  void validateResults() const final {
    ThrustOpEvaluatorUtils::checkSingleValueResults(this->results_);
    CHECK(!this->results_[0]->isVector());
  }
};  // namespace QueryRenderer

}  // namespace QueryRenderer
