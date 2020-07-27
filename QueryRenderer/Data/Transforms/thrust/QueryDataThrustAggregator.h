#ifndef QUERYRENDERER_THRUST_QUERYDATATHRUSTAGGREGATOR_H_
#define QUERYRENDERER_THRUST_QUERYDATATHRUSTAGGREGATOR_H_

#include <GfxDriver/Drivers/GL/Resources/Types.h>
#include "../../../Utils/AnyDataType.h"
#include "../../../Utils/CudaUtils.h"
#include "../Types.h"

#include "QueryRenderer/Utils/thrust/ThrustExecutionContext.h"

#ifdef HAVE_CUDA
#include <thrust/device_ptr.h>
#else
namespace thrust {
template <typename T>
struct device_ptr {};
}  // namespace thrust
#endif  // HAVE_CUDA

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

namespace thrust {

template <typename T, int numElems>
class ThrustVboColumn;

class BaseThrustOpEvaluator : public OpEvaluator {
 public:
  ~BaseThrustOpEvaluator() override = default;

 protected:
  BaseThrustOpEvaluator(const XformOp* prnt_xform_op);

  void setExecutionContext(std::unique_ptr<DataMgrThrustContext> execution_context) {
    CHECK(!execution_context_);
    execution_context_ = std::move(execution_context);
  }

  DataMgrThrustContext& getExecutionContext() {
    CHECK(execution_context_);
    return *execution_context_;
  }

  template <template <typename, int> class Functor, typename... Targs>
  void runMultiTypeOp(const QueryDataType columnDataType, Targs&&... Fargs) {
    switch (columnDataType) {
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
            to_string(columnDataType));
    }
  }

  template <QueryDataType DataType>
  static AggDataList createNullDataFromType() {
    return {std::make_shared<AnyDataType>(
        DataType, getNullValue<typename QueryDataTypeSelector<DataType>::type>())};
  }

  template <QueryDataType DataType>
  static AggDataList createEmptyDataFromType() {
    return {std::make_shared<AnyDataType>(
        DataType, typename QueryDataTypeSelector<DataType>::type(0))};
  }

  static AggDataList createSingularNullFromType(const QueryDataType dataType);
  static AggDataList createSingularValueFromType(const QueryDataType dataType);

  virtual void initWithNullData(const QueryDataType dataType) = 0;

  std::unique_ptr<DataMgrThrustContext> execution_context_;

 private:
  virtual void initWithEmptyData(const QueryDataType dataType) = 0;

  friend class OpEvaluator;
};

class ThrustOpEvaluator : public BaseThrustOpEvaluator {
 public:
  ~ThrustOpEvaluator() override = default;

  template <class XformOpClass, typename... Targs>
  static OpEvaluatorShPtr createEvaluator(
      const XformOpClass* prnt_xform_op,
      std::unique_ptr<DataMgrThrustContext> execution_context,
      const ::thrust::device_ptr<int8_t>& thrustDataPtr,
      const size_t numbytes,
      const ThrustInteropBufferMgr::LayoutAttrInfo& inputinfo,
      const GfxDriver::LayoutBuffer* buf,
      const std::shared_ptr<int64_t>& invalidkey,
      Targs&&... Fargs) {
    std::shared_ptr<ThrustOpEvaluator> op(new typename XformOpClass::Evaluator(
        prnt_xform_op, invalidkey ? *invalidkey : 0, Fargs...));
    op->setExecutionContext(std::move(execution_context));
    runOp(op, thrustDataPtr, numbytes, inputinfo, buf, invalidkey);
    return op;
  }

 protected:
  ThrustOpEvaluator(const XformOp* prnt_xform_op, const int64_t invalid_key);
  const int64_t invalid_key_;

  static void runOp(std::shared_ptr<ThrustOpEvaluator>& op_evaluator,
                    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                    const size_t numbytes,
                    const ThrustInteropBufferMgr::LayoutAttrInfo& inputinfo,
                    const GfxDriver::LayoutBuffer* buf,
                    const std::shared_ptr<int64_t>& invalidkey);

  template <template <typename, int> class Functor, typename... Targs>
  void runMultiTypeOp(const QueryDataType columnDataType,
                      const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                      const size_t numbytes,
                      const ThrustInteropBufferMgr::LayoutAttrInfo& inputinfo,
                      const GfxDriver::LayoutBuffer* buf,
                      const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol,
                      Targs&&... Fargs) {
    BaseThrustOpEvaluator::runMultiTypeOp<Functor>(columnDataType,
                                                   invalid_key_,
                                                   thrustDataPtr,
                                                   numbytes,
                                                   inputinfo,
                                                   buf,
                                                   keyCol,
                                                   Fargs...);
  }

 private:
  virtual void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                     const size_t numbytes,
                     const ThrustInteropBufferMgr::LayoutAttrInfo& inputinfo,
                     const QueryDataType columnDataType,
                     const GfxDriver::LayoutBuffer* buf,
                     const std::shared_ptr<ThrustVboColumn<int64_t, 1>>& keyCol);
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
      const XformOpClass* prnt_xform_op,
      const OpEvaluatorShPtr& dep_op,
      std::unique_ptr<DataMgrThrustContext> execution_context,
      Targs&&... Fargs) {
#ifdef HAVE_CUDA
    std::shared_ptr<ThrustDepResultOpEvaluator> op(
        new typename XformOpClass::Evaluator(prnt_xform_op, Fargs...));
    op->setExecutionContext(std::move(execution_context));
    try {
      op->runOpFromDepResults(dep_op);
    } catch (std::bad_alloc& err) {
      throw GfxDriver::OutOfGpuMemoryError(err.what());
    } catch (::thrust::system_error& err) {
      throw std::runtime_error(err.what());
    }
    return op;
#else
    THROW_RUNTIME_EX(
        "Thrust-dependendent transform operators are not supported without CUDA.");
#endif  // HAVE_CUDA
  }

 protected:
  ThrustDepResultOpEvaluator(const XformOp* prnt_xform_op);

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
  ThrustCountOpEvaluator(const XformOp* prnt_xform_op, const int64_t invalid_key);

  void initWithNullData(const QueryDataType dataType) override;

 private:
  void initWithEmptyData(const QueryDataType dataType) override;

  friend class OpEvaluator;
  friend class ThrustOpEvaluator;
};

template <typename AggOp>
class AggCountOpEvaluator : public ThrustCountOpEvaluator {
 public:
  OpType getOpType() const final { return AggOp::operatorType(); }

 private:
  AggCountOpEvaluator(const AggOp* prnt_xform_op)
      : ThrustCountOpEvaluator(prnt_xform_op, 0) {}

  AggCountOpEvaluator(const AggOp* prnt_xform_op, const int64_t invalid_key)
      : ThrustCountOpEvaluator(prnt_xform_op, invalid_key) {}

#ifdef HAVE_CUDA
  void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
             const size_t numbytes,
             const ThrustInteropBufferMgr::LayoutAttrInfo& inputinfo,
             const QueryDataType columnDataType,
             const GfxDriver::LayoutBuffer* buf,
             const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final {
    CHECK(false);  // A specialization override is required.
  }
#endif  // HAVE_CUDA

  friend class OpEvaluator;
  friend class ThrustOpEvaluator;
};

// Count operator specializations
#ifdef HAVE_CUDA
template <>
void AggCountOpEvaluator<AggCountOp>::runOp(
    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
    const size_t numbytes,
    const ThrustInteropBufferMgr::LayoutAttrInfo& inputinfo,
    const QueryDataType columnDataType,
    const GfxDriver::LayoutBuffer* buf,
    const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol);

template <>
void AggCountOpEvaluator<AggValidOp>::runOp(
    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
    const size_t numbytes,
    const ThrustInteropBufferMgr::LayoutAttrInfo& inputinfo,
    const QueryDataType columnDataType,
    const GfxDriver::LayoutBuffer* buf,
    const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol);

template <>
void AggCountOpEvaluator<AggMissingOp>::runOp(
    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
    const size_t numbytes,
    const ThrustInteropBufferMgr::LayoutAttrInfo& inputinfo,
    const QueryDataType columnDataType,
    const GfxDriver::LayoutBuffer* buf,
    const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol);
#endif  // HAVE_CUDA

// Min/Max operators
template <typename AggOp>
class AggMinMaxOpEvaluator : public ThrustOpEvaluator {
 public:
  OpType getOpType() const final { return AggOp::operatorType(); }
  void merge(const OpEvaluator& op) final {}
  static void validateData(const AggDataList& data) {}

 private:
  AggMinMaxOpEvaluator(const AggOp* prnt_xform_op)
      : ThrustOpEvaluator(prnt_xform_op, 0) {}
  AggMinMaxOpEvaluator(const AggOp* prnt_xform_op, const int64_t invalid_key)
      : ThrustOpEvaluator(prnt_xform_op, invalid_key) {}

#ifdef HAVE_CUDA
  void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
             const size_t numbytes,
             const ThrustInteropBufferMgr::LayoutAttrInfo& inputinfo,
             const QueryDataType columnDataType,
             const GfxDriver::LayoutBuffer* buf,
             const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final {
    CHECK(false);  // A specialization override is required
  }
#endif  // HAVE_CUDA

  void initWithNullData(const QueryDataType dataType) override {
    results_ = createSingularNullFromType(dataType);
  }

  void initWithEmptyData(const QueryDataType dataType) override {
    initWithNullData(dataType);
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

#ifdef HAVE_CUDA
template <>
void AggMinMaxOpEvaluator<AggMinOp>::runOp(
    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
    const size_t numbytes,
    const ThrustInteropBufferMgr::LayoutAttrInfo& inputinfo,
    const QueryDataType columnDataType,
    const GfxDriver::LayoutBuffer* buf,
    const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol);

template <>
void AggMinMaxOpEvaluator<AggMaxOp>::runOp(
    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
    const size_t numbytes,
    const ThrustInteropBufferMgr::LayoutAttrInfo& inputinfo,
    const QueryDataType columnDataType,
    const GfxDriver::LayoutBuffer* buf,
    const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol);
#endif  // HAVE_CUDA

// Sum operators
class ThrustSumOpEvaluator : public ThrustCountOpEvaluator {
 public:
  ~ThrustSumOpEvaluator() override = default;

 protected:
  ThrustSumOpEvaluator(const XformOp* prnt_xform_op, const int64_t invalid_key);

  void initWithNullData(const QueryDataType dataType) override;

 private:
  void initWithEmptyData(const QueryDataType dataType) override;

  friend class OpEvaluator;
  friend class ThrustOpEvaluator;
};

class AggSumEvaluator : public ThrustSumOpEvaluator {
 public:
  OpType getOpType() const final;

 private:
  AggSumEvaluator(const AggSumOp* prnt_xform_op);
  AggSumEvaluator(const AggSumOp* prnt_xform_op, const int64_t invalid_key);

#ifdef HAVE_CUDA
  void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
             const size_t numbytes,
             const ThrustInteropBufferMgr::LayoutAttrInfo& inputinfo,
             const QueryDataType columnDataType,
             const GfxDriver::LayoutBuffer* buf,
             const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;
#endif  // HAVE_CUDA

  friend class OpEvaluator;
  friend class ThrustOpEvaluator;
};

class AggSqDiffSumEvaluator : public ThrustSumOpEvaluator {
 public:
  OpType getOpType() const final;

 private:
  AggSqDiffSumEvaluator(const AggSqDiffSumOp* prnt_xform_op);
  AggSqDiffSumEvaluator(const AggSqDiffSumOp* prnt_xform_op, const int64_t invalid_key);
  AggSqDiffSumEvaluator(const AggSqDiffSumOp* prnt_xform_op,
                        const int64_t invalid_key,
                        const OpEvaluatorShPtr& avgOp);

#ifdef HAVE_CUDA
  void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
             const size_t numbytes,
             const ThrustInteropBufferMgr::LayoutAttrInfo& inputinfo,
             const QueryDataType columnDataType,
             const GfxDriver::LayoutBuffer* buf,
             const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;
#endif  // HAVE_CUDA

  void initWithNullData(const QueryDataType dataType) final;
  void initWithEmptyData(const QueryDataType dataType) final;

  std::shared_ptr<AnyDataType> avg_result_;

  friend class OpEvaluator;
  friend class ThrustOpEvaluator;
};

// Distinct operators
class AggDistinctEvaluator : public ThrustOpEvaluator {
 public:
  OpType getOpType() const final;
  static OpEvaluatorShPtr mergeEvaluators(std::vector<OpEvaluatorShPtr>& evaluator_data);
  static void validateData(const AggDataList& data);

 private:
  AggDistinctEvaluator(const AggDistinctOp* prnt_xform_op);
  AggDistinctEvaluator(const AggDistinctOp* prnt_xform_op, const int64_t invalid_key);

#ifdef HAVE_CUDA
  void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
             const size_t numbytes,
             const ThrustInteropBufferMgr::LayoutAttrInfo& inputinfo,
             const QueryDataType columnDataType,
             const GfxDriver::LayoutBuffer* buf,
             const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;
#endif  // HAVE_CUDA

  void initWithEmptyData(const QueryDataType dataType) final;
  void initWithNullData(const QueryDataType dataType) final;

  friend class OpEvaluator;
  friend class ThrustOpEvaluator;
};

struct AggDistinctHistogramProps {
  const bool approximate;
  const size_t num_bins;

  AggDistinctHistogramProps(const bool in_approximate = defaultApproximate(),
                            const size_t in_num_bins = defaultNumBins());
  AggDistinctHistogramProps(const JSONLocation& json_loc);
  AggDistinctHistogramProps(const std::vector<AnyDataType>& deserializedProps);

  void serialize(std::stringstream& ss) const;
  static std::vector<AnyDataType> deserialize(std::istringstream& ss);

  static decltype(approximate) getApproximateFromJSONObj(const JSONLocation& json_loc);
  static decltype(num_bins) getNumBinsFromJSONObj(const JSONLocation& json_loc);

  static inline decltype(approximate) defaultApproximate() { return true; }
  static inline decltype(num_bins) defaultNumBins() { return 1000; }

 private:
  void _validate();
};

class AggDistinctHistogramEvaluator : public ThrustOpEvaluator {
 public:
  OpType getOpType() const final;
  static OpEvaluatorShPtr mergeEvaluators(std::vector<OpEvaluatorShPtr>& evaluator_data);
  static void validateData(const AggDataList& data);

 private:
  AggDistinctHistogramEvaluator(const AggDistinctHistogramOp* prnt_xform_op);
  AggDistinctHistogramEvaluator(const AggDistinctHistogramOp* prnt_xform_op,
                                const int64_t invalid_key);
  AggDistinctHistogramEvaluator(const AggDistinctHistogramOp* prnt_xform_op,
                                const int64_t invalid_key,
                                const AggDistinctHistogramProps& props);
  AggDistinctHistogramEvaluator(const AggDistinctHistogramOp* prnt_xform_op,
                                const std::vector<AnyDataType>& deserializedProps);

#ifdef HAVE_CUDA
  void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
             const size_t numbytes,
             const ThrustInteropBufferMgr::LayoutAttrInfo& inputinfo,
             const QueryDataType columnDataType,
             const GfxDriver::LayoutBuffer* buf,
             const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) final;
#endif  // HAVE_CUDA

  void initWithEmptyData(const QueryDataType dataType) final;
  void initWithNullData(const QueryDataType dataType) final;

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
  void _validate();
};

class AggQuantileEvaluator : public ThrustDepResultOpEvaluator {
 public:
  OpType getOpType() const final;
  static OpEvaluatorShPtr create(
      const AggQuantileOp* prnt_xform_op,
      Data_Namespace::DataMgr& data_mgr,
      const std::unordered_map<std::string, OpEvaluatorShPtr>& dependencyResults,
      const std::string& distincthistogramattr,
      const AggQuantileProps& props);

 protected:
  AggQuantileEvaluator(const AggQuantileOp* prnt_xform_op);
  AggQuantileEvaluator(const AggQuantileOp* prnt_xform_op, const AggQuantileProps& props);

 private:
  const AggQuantileProps props_;

  void runOpFromHistogramResults(
      const std::vector<std::shared_ptr<AnyDataType>>& distinct_histogram_results);

  void initWithEmptyData(const QueryDataType dataType) final;
  void initWithNullData(const QueryDataType dataType) final;
};

class AggTopBottomKEvaluator : public ThrustDepResultOpEvaluator {
 public:
  OpType getOpType() const final;
  static OpEvaluatorShPtr mergeEvaluators(std::vector<OpEvaluatorShPtr>& evaluator_data);
  static void validateData(const AggDataList& data);

 private:
  AggTopBottomKEvaluator(const AggTopBottomKOp* prnt_xform_op);
  AggTopBottomKEvaluator(const AggTopBottomKOp* prnt_xform_op,
                         const bool ascending,
                         const uint16_t k);

#ifdef HAVE_CUDA
  void runOpFromDepResults(const OpEvaluatorShPtr& distinct_histogram_op) final;
#endif  // HAVE_CUDA

  void initWithEmptyData(const QueryDataType dataType) final;
  void initWithNullData(const QueryDataType dataType) final;

  const bool asc_;
  const uint16_t k_;

  friend class OpEvaluator;
  friend class ThrustDepResultOpEvaluator;
};

}  // namespace thrust
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_THRUST_QUERYDATATHRUSTAGGREGATOR_H_
