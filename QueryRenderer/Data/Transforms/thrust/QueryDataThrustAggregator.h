#ifndef QUERYRENDERER_THRUST_QUERYDATATHRUSTAGGREGATOR_H_
#define QUERYRENDERER_THRUST_QUERYDATATHRUSTAGGREGATOR_H_

#include <GfxDriver/Drivers/GL/Resources/Types.h>
#include "../../../Utils/AnyDataType.h"
#include "../../../Utils/CudaUtils.h"
#include "../Types.h"

#ifdef HAVE_CUDA
#include <thrust/device_ptr.h>
#else
namespace thrust {
template <typename T>
struct device_ptr {};
}  // namespace thrust
#endif  // HAVE_CUDA

namespace QueryRenderer {
namespace thrust {

template <typename T, int numElems>
class ThrustVboColumn;

class BaseThrustOpEvaluator : public OpEvaluator {
 public:
  virtual ~BaseThrustOpEvaluator() {}

 protected:
  BaseThrustOpEvaluator(const XformOp* prnt_xform_op) : OpEvaluator(prnt_xform_op) {}

  template <template <typename, int> class Functor, typename... Targs>
  void runMultiTypeOp(const QueryDataType columnDataType, Targs&&... Fargs) {
    switch (columnDataType) {
      case QueryDataType::INT:
        results_ =
            Functor<QueryDataTypeSelector<QueryDataType::INT>::type, 1>::eval(Fargs...);
        break;
      case QueryDataType::UINT:
        results_ =
            Functor<QueryDataTypeSelector<QueryDataType::UINT>::type, 1>::eval(Fargs...);
        break;
      case QueryDataType::FLOAT:
        results_ =
            Functor<QueryDataTypeSelector<QueryDataType::FLOAT>::type, 1>::eval(Fargs...);
        break;
      case QueryDataType::DOUBLE:
        results_ = Functor<QueryDataTypeSelector<QueryDataType::DOUBLE>::type, 1>::eval(
            Fargs...);
        break;
      case QueryDataType::UINT64:
        results_ = Functor<QueryDataTypeSelector<QueryDataType::UINT64>::type, 1>::eval(
            Fargs...);
        break;
      case QueryDataType::INT64:
        results_ =
            Functor<QueryDataTypeSelector<QueryDataType::INT64>::type, 1>::eval(Fargs...);
        break;
      default:
        throw std::runtime_error(
            "Cannot run a valid thrust aggregation on data of type " +
            to_string(columnDataType));
    }
  }

  static void checkSingleValueResults(const AggDataList& r) {
    CHECK_EQ(r.size(), 1);
    CHECK(r[0] != nullptr);
  }

  static void checkSingleValueResultsForMerge(const AggDataList& r1,
                                              const AggDataList& r2) {
    CHECK_EQ(r1.size(), 1);
    CHECK_EQ(r2.size(), r1.size());
    CHECK(r1[0] != nullptr);
    CHECK(r2[0] != nullptr);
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

  static AggDataList createSingularNullFromType(const QueryDataType dataType) {
    switch (dataType) {
      case QueryDataType::INT:
        return createNullDataFromType<QueryDataType::INT>();
        break;
      case QueryDataType::UINT:
        return createNullDataFromType<QueryDataType::UINT>();
        break;
      case QueryDataType::FLOAT:
        return createNullDataFromType<QueryDataType::FLOAT>();
        break;
      case QueryDataType::DOUBLE:
        return createNullDataFromType<QueryDataType::DOUBLE>();
        break;
      case QueryDataType::UINT64:
        return createNullDataFromType<QueryDataType::UINT64>();
        break;
      case QueryDataType::INT64:
        return createNullDataFromType<QueryDataType::INT64>();
        break;
      default:
        throw std::runtime_error("Cannot init null data with type " +
                                 to_string(dataType));
    }
  }

  static AggDataList createSingularValueFromType(const QueryDataType dataType) {
    switch (dataType) {
      case QueryDataType::INT:
        return createEmptyDataFromType<QueryDataType::INT>();
        break;
      case QueryDataType::UINT:
        return createEmptyDataFromType<QueryDataType::UINT>();
        break;
      case QueryDataType::FLOAT:
        return createEmptyDataFromType<QueryDataType::FLOAT>();
        break;
      case QueryDataType::DOUBLE:
        return createEmptyDataFromType<QueryDataType::DOUBLE>();
        break;
      case QueryDataType::UINT64:
        return createEmptyDataFromType<QueryDataType::UINT64>();
        break;
      case QueryDataType::INT64:
        return createEmptyDataFromType<QueryDataType::INT64>();
        break;
      default:
        throw std::runtime_error("Cannot init null data with type " +
                                 to_string(dataType));
    }
  }

  virtual void initWithNullData(const QueryDataType dataType) = 0;

 private:
  virtual void initWithEmptyData(const QueryDataType dataType) = 0;

  friend class OpEvaluator;
};

class ThrustOpEvaluator : public BaseThrustOpEvaluator {
 public:
  virtual ~ThrustOpEvaluator() {}

  template <class XformOpClass, typename... Targs>
  static OpEvaluatorShPtr createEvaluator(
      const XformOpClass* prnt_xform_op,
      const ::thrust::device_ptr<int8_t>& thrustDataPtr,
      const size_t numbytes,
      const CudaMappedBuffers::InputInfo& inputinfo,
      const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
      const std::shared_ptr<int64_t>& invalidkey,
      Targs&&... Fargs) {
    std::shared_ptr<ThrustOpEvaluator> op(new typename XformOpClass::Evaluator(
        prnt_xform_op, invalidkey ? *invalidkey : 0, Fargs...));
    runOp(op, thrustDataPtr, numbytes, inputinfo, buf, invalidkey);
    return op;
  }

 protected:
  ThrustOpEvaluator(const XformOp* prnt_xform_op, const int64_t invalid_key)
      : BaseThrustOpEvaluator(prnt_xform_op), invalid_key_(invalid_key) {}
  const int64_t invalid_key_;

  static void runOp(std::shared_ptr<ThrustOpEvaluator>& op_evaluator,
                    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                    const size_t numbytes,
                    const CudaMappedBuffers::InputInfo& inputinfo,
                    const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
                    const std::shared_ptr<int64_t>& invalidkey);

  template <template <typename, int> class Functor, typename... Targs>
  void runMultiTypeOp(const QueryDataType columnDataType,
                      const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                      const size_t numbytes,
                      const CudaMappedBuffers::InputInfo& inputinfo,
                      const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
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
                     const CudaMappedBuffers::InputInfo& inputinfo,
                     const QueryDataType columnDataType,
                     const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
                     const std::shared_ptr<ThrustVboColumn<int64_t, 1>>& keyCol) {
    CHECK(false) << "Thrust op evaluation for operator " << getOpType() << " on column \""
                 << inputinfo.attrName << " is not supported.";
  }
};

class ThrustCountOpEvaluator : public ThrustOpEvaluator {
 public:
  virtual ~ThrustCountOpEvaluator() {}

  void merge(const OpEvaluator& op) override final {
    const auto& op_results = op.getResults();
    checkSingleValueResultsForMerge(results_, op_results);
    *(results_[0]) += *(op_results[0]);
  }
  static void validateData(const AggDataList& data) {
    checkSingleValueResults(data);
    CHECK(!data[0]->isVector());
  }

 protected:
  ThrustCountOpEvaluator(const XformOp* prnt_xform_op, const int64_t invalid_key)
      : ThrustOpEvaluator(prnt_xform_op, invalid_key) {}

  virtual void initWithNullData(const QueryDataType dataType) override {
    initWithEmptyData(dataType);
  }

 private:
  virtual void initWithEmptyData(const QueryDataType dataType) override {
    results_ = {std::make_shared<AnyDataType>(QueryDataType::UINT, uint32_t(0))};
  }

  friend class OpEvaluator;
  friend class ThrustOpEvaluator;
};

class ThrustSumOpEvaluator : public ThrustCountOpEvaluator {
 public:
  virtual ~ThrustSumOpEvaluator() {}

 protected:
  ThrustSumOpEvaluator(const XformOp* prnt_xform_op, const int64_t invalid_key)
      : ThrustCountOpEvaluator(prnt_xform_op, invalid_key) {}

  virtual void initWithNullData(const QueryDataType dataType) override {
    results_ = createSingularNullFromType(dataType);
  }

 private:
  virtual void initWithEmptyData(const QueryDataType dataType) override {
    results_ = createSingularValueFromType(dataType);
  }

  friend class OpEvaluator;
  friend class ThrustOpEvaluator;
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
  virtual ~ThrustDepResultOpEvaluator() {}

  template <class XformOpClass, typename... Targs>
  static OpEvaluatorShPtr createEvaluator(const XformOpClass* prnt_xform_op,
                                          const OpEvaluatorShPtr& dep_op,
                                          Targs&&... Fargs) {
#ifdef HAVE_CUDA
    std::shared_ptr<ThrustDepResultOpEvaluator> op(
        new typename XformOpClass::Evaluator(prnt_xform_op, Fargs...));
    try {
      op->runOpFromDepResults(dep_op);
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
  ThrustDepResultOpEvaluator(const XformOp* prnt_xform_op)
      : BaseThrustOpEvaluator(prnt_xform_op) {}

 private:
  virtual void runOpFromDepResults(const OpEvaluatorShPtr& dep_op) {
    CHECK(dep_op);
    CHECK(false) << "Thrust op evaluation for operator " << getOpType()
                 << " with dependency " << dep_op->getOpType() << "is not supported.";
  }
};

}  // namespace thrust
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_THRUST_QUERYDATATHRUSTAGGREGATOR_H_
