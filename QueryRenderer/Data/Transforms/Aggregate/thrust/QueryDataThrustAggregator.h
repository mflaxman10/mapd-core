#pragma once

#include <thrust/system/system_error.h>

#include "GfxDriver/Resources/Types.h"
#include "QueryRenderer/Data/Transforms/OpEvaluator.h"
#include "QueryRenderer/Interop/InteropBufferInfo.h"
#include "QueryRenderer/Utils/AnyDataType.h"
#include "QueryRenderer/Utils/thrust/ThrustExecutionContext.h"

namespace QueryRenderer {

class AggCountOp;
class AggValidOp;
class AggMissingOp;
class AggMinOp;
class AggMaxOp;
class AggSumOp;
class AggSqDiffSumOp;
class AggDistinctOp;
class AggDistinctHistogramOp;
class AggQuantileOp;
class AggTopBottomKOp;
class JSONLocation;

template <typename T, int NUM_ELEMS>
class ThrustBufferColumn;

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

// Count operators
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

template <typename AggOp>
class AggCountOpEvaluator : public ThrustCountOpEvaluator {
 public:
  AggCountOpEvaluator(const AggOp* parent_xform_op)
      : ThrustCountOpEvaluator(parent_xform_op) {}

  AggCountOpEvaluator(const AggOp* parent_xform_op, const int64_t invalid_key)
      : ThrustCountOpEvaluator(parent_xform_op, invalid_key) {}

  OpType getOpType() const final { return AggOp::operatorType(); }

 private:
  void runOp(const InteropBufferInfo& interop_buffer_info,
             const LayoutAttrInfo& input_info,
             const QueryDataType column_data_type,
             const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col) final {
    CHECK(false);  // A specialization override is required.
  }

  friend class OpEvaluator;
  friend class ThrustOpEvaluator;
};

// Count operator specializations
template <>
void AggCountOpEvaluator<AggCountOp>::runOp(
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col);

template <>
void AggCountOpEvaluator<AggValidOp>::runOp(
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col);

template <>
void AggCountOpEvaluator<AggMissingOp>::runOp(
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col);

// Min/Max operators
template <typename AggOp>
class AggMinMaxOpEvaluator : public ThrustOpEvaluator {
 public:
  AggMinMaxOpEvaluator(const AggOp* parent_xform_op)
      : ThrustOpEvaluator(parent_xform_op) {}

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

// min/max operator specializations
template <>
void AggMinMaxOpEvaluator<AggMinOp>::merge(const OpEvaluator& op);

template <>
void AggMinMaxOpEvaluator<AggMinOp>::validateData(const AggDataList& data);

template <>
void AggMinMaxOpEvaluator<AggMaxOp>::merge(const OpEvaluator& op);

template <>
void AggMinMaxOpEvaluator<AggMaxOp>::validateData(const AggDataList& data);

template <>
void AggMinMaxOpEvaluator<AggMinOp>::runOp(
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col);

template <>
void AggMinMaxOpEvaluator<AggMaxOp>::runOp(
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col);

// Sum operators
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

class AggSumEvaluator : public ThrustSumOpEvaluator {
 public:
  AggSumEvaluator(const AggSumOp* parent_xform_op);

  OpType getOpType() const final;

 private:
  void runOp(const InteropBufferInfo& interop_buffer_info,
             const LayoutAttrInfo& input_info,
             const QueryDataType column_data_type,
             const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col) final;

  friend class OpEvaluator;
  friend class ThrustOpEvaluator;
};

class AggSqDiffSumEvaluator : public ThrustSumOpEvaluator {
 public:
  AggSqDiffSumEvaluator(const AggSqDiffSumOp* parent_xform_op);
  AggSqDiffSumEvaluator(const AggSqDiffSumOp* parent_xform_op,
                        const OpEvaluatorShPtr& avg_op);

  OpType getOpType() const final;

 private:
  void runOp(const InteropBufferInfo& interop_buffer_info,
             const LayoutAttrInfo& input_info,
             const QueryDataType column_data_type,
             const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col) final;

  void initWithNullData(const QueryDataType data_type) final;
  void initWithEmptyData(const QueryDataType data_type) final;

  std::shared_ptr<AnyDataType> avg_result_;

  friend class OpEvaluator;
  friend class ThrustOpEvaluator;
};

// Distinct operators
class AggDistinctEvaluator : public ThrustOpEvaluator {
 public:
  AggDistinctEvaluator(const AggDistinctOp* parent_xform_op);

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

  friend class OpEvaluator;
  friend class ThrustOpEvaluator;
};

struct AggDistinctHistogramProps {
  const bool approximate;
  const size_t num_bins;

  AggDistinctHistogramProps(const bool in_approximate = defaultApproximate(),
                            const size_t in_num_bins = defaultNumBins());
  AggDistinctHistogramProps(const JSONLocation& json_loc);
  AggDistinctHistogramProps(const std::vector<AnyDataType>& deserialized_props);

  void serialize(std::stringstream& ss) const;
  static std::vector<AnyDataType> deserialize(std::istringstream& ss);

  static decltype(approximate) getApproximateFromJSONObj(const JSONLocation& json_loc);
  static decltype(num_bins) getNumBinsFromJSONObj(const JSONLocation& json_loc);

  static inline decltype(approximate) defaultApproximate() { return true; }
  static inline decltype(num_bins) defaultNumBins() { return 1000; }

 private:
  void validate();
};

class AggDistinctHistogramEvaluator : public ThrustOpEvaluator {
 public:
  AggDistinctHistogramEvaluator(const AggDistinctHistogramOp* parent_xform_op);
  AggDistinctHistogramEvaluator(const AggDistinctHistogramOp* parent_xform_op,
                                const AggDistinctHistogramProps& props);
  AggDistinctHistogramEvaluator(const AggDistinctHistogramOp* parent_xform_op,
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

  const AggDistinctHistogramProps props_;

  friend class OpEvaluator;
  friend class ThrustOpEvaluator;
};

struct AggQuantileProps : public AggDistinctHistogramProps {
  uint16_t num_quantiles;
  bool include_extrema;

  AggQuantileProps(
      const uint16_t in_num_quantiles = defaultNumQuantiles(),
      const bool in_include_extrema = defaultIncludeExtrema(),
      const bool in_approximate = AggDistinctHistogramProps::defaultApproximate(),
      const size_t in_num_bins = AggDistinctHistogramProps::defaultNumBins());
  AggQuantileProps(const JSONLocation& json_loc);

  void serialize(std::stringstream& ss) const;
  static std::vector<AnyDataType> deserialize(std::istringstream& ss);

  static decltype(num_quantiles) getNumQuantilesFromJSONObj(const JSONLocation& json_loc);
  static decltype(include_extrema) getIncludeExtremaFromJSONObj(
      const JSONLocation& json_loc);

  static inline decltype(num_quantiles) defaultNumQuantiles() { return 2; }
  static inline decltype(include_extrema) defaultIncludeExtrema() { return false; }

 private:
  void validate();
};

class AggQuantileEvaluator : public ThrustDepResultOpEvaluator {
 public:
  OpType getOpType() const final;
  static OpEvaluatorShPtr create(
      const AggQuantileOp* parent_xform_op,
      Data_Namespace::DataMgr& data_mgr,
      const std::unordered_map<std::string, OpEvaluatorShPtr>& dependency_results,
      const std::string& distinct_histogram_attr,
      const AggQuantileProps& props);

 protected:
  AggQuantileEvaluator(const AggQuantileOp* parent_xform_op);
  AggQuantileEvaluator(const AggQuantileOp* parent_xform_op,
                       const AggQuantileProps& props);

 private:
  const AggQuantileProps props_;

  void runOpFromHistogramResults(
      const std::vector<std::shared_ptr<AnyDataType>>& distinct_histogram_results);

  void initWithEmptyData(const QueryDataType data_type) final;
  void initWithNullData(const QueryDataType data_type) final;
};

class AggTopBottomKEvaluator : public ThrustDepResultOpEvaluator {
 public:
  AggTopBottomKEvaluator(const AggTopBottomKOp* parent_xform_op);
  AggTopBottomKEvaluator(const AggTopBottomKOp* parent_xform_op,
                         const bool ascending,
                         const uint16_t k);

  OpType getOpType() const final;
  static OpEvaluatorShPtr mergeEvaluators(std::vector<OpEvaluatorShPtr>& evaluator_data);
  static void validateData(const AggDataList& data);

 private:
  void runOpFromDepResults(const OpEvaluatorShPtr& distinct_histogram_op) final;

  void initWithEmptyData(const QueryDataType data_type) final;
  void initWithNullData(const QueryDataType data_type) final;

  const bool asc_;
  const uint16_t k_;

  friend class OpEvaluator;
  friend class ThrustDepResultOpEvaluator;
};

}  // namespace QueryRenderer
