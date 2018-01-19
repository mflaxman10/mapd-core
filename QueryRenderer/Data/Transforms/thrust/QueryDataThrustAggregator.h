#ifndef QUERYRENDERER_THRUST_QUERYDATATHRUSTITERATOR_H_
#define QUERYRENDERER_THRUST_QUERYDATATHRUSTITERATOR_H_

#include "../../../Utils/AnyDataType.h"
#include "../Types.h"
#include <Rendering/Renderer/GL/Resources/Types.h>
#include <thrust/device_ptr.h>

namespace QueryRenderer {
namespace thrust {

template <typename T, int numElems>
class ThrustVboColumn;

class ThrustOpEvaluator : public OpEvaluator {
 public:
  virtual ~ThrustOpEvaluator() {}

  template <class EvaluatorClass, typename... Targs>
  static OpEvaluatorShPtr createEvaluator(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                                          const size_t numbytes,
                                          const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                                          const std::shared_ptr<int64_t>& invalidkey,
                                          const std::string& columnName,
                                          const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                                          Targs&&... Fargs) {
    std::shared_ptr<ThrustOpEvaluator> op(new EvaluatorClass(invalidkey ? *invalidkey : 0, Fargs...));
    runOp(op, thrustDataPtr, numbytes, buf, invalidkey, columnName, dataLayout);
    return op;
  }

  template <class EvaluatorClass>
  static OpEvaluatorShPtr createEmptyEvaluator() {
    std::shared_ptr<EvaluatorClass> rtn(new EvaluatorClass(0));
    rtn->result_ = EvaluatorClass::createEmptyData();
    return rtn;
  }

  template <class EvaluatorClass>
  static OpEvaluatorShPtr createEvaluatorFromData(const std::shared_ptr<AnyDataType>& data) {
    CHECK(data);
    EvaluatorClass::validateData(data);
    std::shared_ptr<EvaluatorClass> rtn(new EvaluatorClass(0));
    rtn->result_ = data;
    return rtn;
  }

 protected:
  ThrustOpEvaluator(const int64_t invalid_key) : OpEvaluator(), invalid_key_(invalid_key) {}
  const int64_t invalid_key_;

  static void runOp(std::shared_ptr<ThrustOpEvaluator>& op_evaluator,
                    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                    const size_t numbytes,
                    const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                    const std::shared_ptr<int64_t>& invalidkey,
                    const std::string& columnName,
                    const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout);

  template <template <typename, int> class Functor, typename... Targs>
  void runMultiTypeOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                      const size_t numbytes,
                      const std::string& columnName,
                      const QueryDataType columnDataType,
                      const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                      const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                      const std::shared_ptr<ThrustVboColumn<int64_t, 1>>& keyCol,
                      Targs&&... Fargs) {
    switch (columnDataType) {
      case QueryDataType::INT:
        result_ = Functor<QueryDataTypeSelector<QueryDataType::INT>::type, 1>::eval(
            thrustDataPtr, numbytes, columnName, buf, dataLayout, keyCol, invalid_key_, Fargs...);
        break;
      case QueryDataType::UINT:
        result_ = Functor<QueryDataTypeSelector<QueryDataType::UINT>::type, 1>::eval(
            thrustDataPtr, numbytes, columnName, buf, dataLayout, keyCol, invalid_key_, Fargs...);
        break;
      case QueryDataType::FLOAT:
        result_ = Functor<QueryDataTypeSelector<QueryDataType::FLOAT>::type, 1>::eval(
            thrustDataPtr, numbytes, columnName, buf, dataLayout, keyCol, invalid_key_, Fargs...);
        break;
      case QueryDataType::DOUBLE:
        result_ = Functor<QueryDataTypeSelector<QueryDataType::DOUBLE>::type, 1>::eval(
            thrustDataPtr, numbytes, columnName, buf, dataLayout, keyCol, invalid_key_, Fargs...);
        break;
      case QueryDataType::UINT64:
        result_ = Functor<QueryDataTypeSelector<QueryDataType::UINT64>::type, 1>::eval(
            thrustDataPtr, numbytes, columnName, buf, dataLayout, keyCol, invalid_key_, Fargs...);
        break;
      case QueryDataType::INT64:
        result_ = Functor<QueryDataTypeSelector<QueryDataType::INT64>::type, 1>::eval(
            thrustDataPtr, numbytes, columnName, buf, dataLayout, keyCol, invalid_key_, Fargs...);
        break;
      default:
        throw std::runtime_error("Cannot run a valid thrust aggregation on attribute \"" + columnName + "\" of type " +
                                 to_string(columnDataType));
    }
  }

 private:
  virtual void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
                     const size_t numbytes,
                     const std::string& columnName,
                     const QueryDataType columnDataType,
                     const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
                     const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                     const std::shared_ptr<ThrustVboColumn<int64_t, 1>>& keyCol) {
    CHECK(false) << "Op evaluation is for column \"" << columnName << "\" is not supported.";
  }
};

/*********************** COUNT evaluator ***********************/
class ColCount : public ThrustOpEvaluator {
 public:
  void merge(const OpEvaluator& op) override final {
    CHECK(result_);
    *result_ += *(op.getResult());
  }

 private:
  ColCount(const int64_t invalid_key) : ThrustOpEvaluator(invalid_key) {}

  void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
             const size_t numbytes,
             const std::string& columnName,
             const QueryDataType columnDataType,
             const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
             const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
             const std::shared_ptr<ThrustVboColumn<int64_t, 1>>& keyCol) final;

  static void validateData(const std::shared_ptr<AnyDataType>& data) {
    CHECK(data->getType() == QueryDataType::UINT);
    CHECK(!data->isVector());
  }

  static std::shared_ptr<AnyDataType> createEmptyData() {
    return std::make_shared<AnyDataType>(QueryDataType::UINT, 0);
  }

  friend class ThrustOpEvaluator;
};

/*********************** VALID evaluation ***********************/
class ColValid : public ThrustOpEvaluator {
 public:
  void merge(const OpEvaluator& op) override final {
    CHECK(result_);
    *result_ += *(op.getResult());
  }

 private:
  ColValid(const int64_t invalid_key) : ThrustOpEvaluator(invalid_key) {}

  void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
             const size_t numbytes,
             const std::string& columnName,
             const QueryDataType columnDataType,
             const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
             const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
             const std::shared_ptr<ThrustVboColumn<int64_t, 1>>& keyCol) final;

  static void validateData(const std::shared_ptr<AnyDataType>& data) {
    CHECK(data->getType() == QueryDataType::UINT);
    CHECK(!data->isVector());
  }

  static std::shared_ptr<AnyDataType> createEmptyData() {
    return std::make_shared<AnyDataType>(QueryDataType::UINT, 0);
  }

  friend class ThrustOpEvaluator;
};

/********************** MISSING evaluation **********************/
class ColMissing : public ThrustOpEvaluator {
 public:
  void merge(const OpEvaluator& op) override final {
    CHECK(result_);
    *result_ += *(op.getResult());
  }

 private:
  ColMissing(const int64_t invalid_key) : ThrustOpEvaluator(invalid_key) {}

  void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
             const size_t numbytes,
             const std::string& columnName,
             const QueryDataType columnDataType,
             const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
             const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
             const std::shared_ptr<ThrustVboColumn<int64_t, 1>>& keyCol) final;

  static void validateData(const std::shared_ptr<AnyDataType>& data) {
    CHECK(data->getType() == QueryDataType::UINT);
    CHECK(!data->isVector());
  }

  static std::shared_ptr<AnyDataType> createEmptyData() {
    return std::make_shared<AnyDataType>(QueryDataType::UINT, 0);
  }

  friend class ThrustOpEvaluator;
};

/************************ MIN evaluation ************************/
class ColMin : public ThrustOpEvaluator {
 public:
  void merge(const OpEvaluator& op) override final {
    CHECK(result_);
    // NOTE: a valid result in op will be checked in op.getResult()
    *result_ = std::min(*result_, *op.getResult());
  }

 private:
  ColMin(const int64_t invalid_key) : ThrustOpEvaluator(invalid_key) {}

  void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
             const size_t numbytes,
             const std::string& columnName,
             const QueryDataType columnDataType,
             const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
             const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
             const std::shared_ptr<ThrustVboColumn<int64_t, 1>>& keyCol) final;

  static void validateData(const std::shared_ptr<AnyDataType>& data) { CHECK(!data->isVector()); }

  static std::shared_ptr<AnyDataType> createEmptyData() {
    return std::make_shared<AnyDataType>(QueryDataType::INT, std::numeric_limits<int>::max());
  }

  friend class ThrustOpEvaluator;
};

/************************ MAX evaluation ************************/
class ColMax : public ThrustOpEvaluator {
 public:
  void merge(const OpEvaluator& op) override final {
    CHECK(result_);
    // NOTE: a valid result in op will be checked in op.getResult()
    *result_ = std::max(*result_, *op.getResult());
  }

 private:
  ColMax(const int64_t invalid_key) : ThrustOpEvaluator(invalid_key) {}

  void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
             const size_t numbytes,
             const std::string& columnName,
             const QueryDataType columnDataType,
             const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
             const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
             const std::shared_ptr<ThrustVboColumn<int64_t, 1>>& keyCol) final;

  static void validateData(const std::shared_ptr<AnyDataType>& data) { CHECK(!data->isVector()); }

  static std::shared_ptr<AnyDataType> createEmptyData() {
    return std::make_shared<AnyDataType>(QueryDataType::INT, std::numeric_limits<int>::lowest());
  }

  friend class ThrustOpEvaluator;
};

/*********************** SUM evaluation ***********************/
class ColSum : public ThrustOpEvaluator {
 public:
  void merge(const OpEvaluator& op) override final {
    CHECK(result_);
    // NOTE: a valid result in op will be checked in op.getResult()
    *result_ += *(op.getResult());
  }

 private:
  ColSum(const int64_t invalid_key) : ThrustOpEvaluator(invalid_key) {}

  void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
             const size_t numbytes,
             const std::string& columnName,
             const QueryDataType columnDataType,
             const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
             const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
             const std::shared_ptr<ThrustVboColumn<int64_t, 1>>& keyCol) final;

  static void validateData(const std::shared_ptr<AnyDataType>& data) { CHECK(!data->isVector()); }
  static std::shared_ptr<AnyDataType> createEmptyData() { return std::make_shared<AnyDataType>(QueryDataType::INT, 0); }

  friend class ThrustOpEvaluator;
};

/******************** SQDIFFSUM evaluation ********************/
class ColSqDiffSum : public ThrustOpEvaluator {
 public:
  void merge(const OpEvaluator& op) override final {
    CHECK(result_);
    // NOTE: a valid result in op will be checked in op.getResult()
    *result_ += *(op.getResult());
  }

 private:
  ColSqDiffSum(const int64_t invalid_key) : ThrustOpEvaluator(invalid_key) {}

  ColSqDiffSum(const int64_t invalid_key, const OpEvaluatorShPtr& avgOp)
      : ThrustOpEvaluator(invalid_key), avg_result_(avgOp ? avgOp->getResult() : nullptr) {
    CHECK(avg_result_);
  }

  void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
             const size_t numbytes,
             const std::string& columnName,
             const QueryDataType columnDataType,
             const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
             const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
             const std::shared_ptr<ThrustVboColumn<int64_t, 1>>& keyCol) final;

  static void validateData(const std::shared_ptr<AnyDataType>& data) { CHECK(!data->isVector()); }
  static std::shared_ptr<AnyDataType> createEmptyData() { return std::make_shared<AnyDataType>(QueryDataType::INT, 0); }

  const std::shared_ptr<AnyDataType> avg_result_;

  friend class ThrustOpEvaluator;
};

/********************* DISTINCT evaluation *********************/
class ColDistinct : public ThrustOpEvaluator {
 public:
  static OpEvaluatorShPtr mergeThreads(std::vector<std::future<OpEvaluatorShPtr>>& thread_data) {
    auto elemitr = thread_data.begin();
    auto op_eval = elemitr->get();
    CHECK(op_eval);
    // NOTE: a valid result in op will be checked in op.getResult()
    auto opresult = op_eval->getResult();
    switch (opresult->getType()) {
      case QueryDataType::INT:
        opresult->set(
            DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::INT>::type>::apply(thread_data, *opresult));
        break;
      case QueryDataType::UINT:
        opresult->set(
            DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::UINT>::type>::apply(thread_data, *opresult));
        break;
      case QueryDataType::FLOAT:
        opresult->set(
            DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::FLOAT>::type>::apply(thread_data, *opresult));
        break;
      case QueryDataType::DOUBLE:
        opresult->set(
            DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::DOUBLE>::type>::apply(thread_data, *opresult));
        break;
      case QueryDataType::UINT64:
        opresult->set(
            DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::UINT64>::type>::apply(thread_data, *opresult));
        break;
      case QueryDataType::INT64:
        opresult->set(
            DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::INT64>::type>::apply(thread_data, *opresult));
        break;
      default:
        CHECK(false) << opresult->getType();
        break;
    }
    return op_eval;
  }

 private:
  ColDistinct(const int64_t invalid_key) : ThrustOpEvaluator(invalid_key) {}

  void runOp(const ::thrust::device_ptr<int8_t>& thrustDataPtr,
             const size_t numbytes,
             const std::string& columnName,
             const QueryDataType columnDataType,
             const ::Rendering::GL::Resources::GLLayoutManagerBuffer* buf,
             const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
             const std::shared_ptr<ThrustVboColumn<int64_t, 1>>& keyCol) final;

  static void validateData(const std::shared_ptr<AnyDataType>& data) { CHECK(data->isVector()); }
  static std::shared_ptr<AnyDataType> createEmptyData() { return std::make_shared<AnyDataType>(std::vector<int>()); }

  template <typename T>
  struct DistinctResultsUnion {
    static std::vector<T> apply(std::vector<std::future<OpEvaluatorShPtr>>& threadData, AnyDataType& currval) {
      std::vector<T> tmpvec1, tmpvec2;
      std::vector<T>*resultptr = &tmpvec1, *prevresultptr = &tmpvec2;

      CHECK(currval.isVector());
      auto& currresultvec = currval.getVectorRef<T>();

      auto currelemitr = threadData.begin();
      if (++currelemitr != threadData.end()) {
        auto opptr = currelemitr->get();
        CHECK(opptr);
        auto val = opptr->getResult();
        CHECK(val->isVector());
        CHECK(currval.getType() == val->getType()) << "currval: " << currval.getType() << ", val: " << val->getType();
        auto& distinctresultvec = val->getVectorRef<T>();
        std::set_union(currresultvec.begin(),
                       currresultvec.end(),
                       distinctresultvec.begin(),
                       distinctresultvec.end(),
                       std::back_inserter(*resultptr));

        while (++currelemitr != threadData.end()) {
          // swap, but handle the original results - doing this to avoid a copy
          std::swap(resultptr, prevresultptr);
          opptr = currelemitr->get();
          CHECK(opptr);
          val = opptr->getResult();
          CHECK(val->isVector());
          CHECK(currval.getType() == val->getType()) << "currval: " << currval.getType() << ", val: " << val->getType();
          auto& distinctresultvec = val->getVectorRef<T>();
          resultptr->clear();
          std::set_union(prevresultptr->begin(),
                         prevresultptr->end(),
                         distinctresultvec.begin(),
                         distinctresultvec.end(),
                         std::back_inserter(*resultptr));
        }
      }

      return *resultptr;
    }
  };

  friend class ThrustOpEvaluator;
};

}  // namespace thrust
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_THRUST_QUERYDATATHRUSTITERATOR_H_
