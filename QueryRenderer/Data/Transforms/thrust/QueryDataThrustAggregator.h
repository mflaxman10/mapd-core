#ifndef QUERYRENDERER_THRUST_QUERYDATATHRUSTAGGREGATOR_H_
#define QUERYRENDERER_THRUST_QUERYDATATHRUSTAGGREGATOR_H_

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
        results_ = Functor<QueryDataTypeSelector<QueryDataType::INT>::type, 1>::eval(
            thrustDataPtr, numbytes, columnName, buf, dataLayout, keyCol, invalid_key_, Fargs...);
        break;
      case QueryDataType::UINT:
        results_ = Functor<QueryDataTypeSelector<QueryDataType::UINT>::type, 1>::eval(
            thrustDataPtr, numbytes, columnName, buf, dataLayout, keyCol, invalid_key_, Fargs...);
        break;
      case QueryDataType::FLOAT:
        results_ = Functor<QueryDataTypeSelector<QueryDataType::FLOAT>::type, 1>::eval(
            thrustDataPtr, numbytes, columnName, buf, dataLayout, keyCol, invalid_key_, Fargs...);
        break;
      case QueryDataType::DOUBLE:
        results_ = Functor<QueryDataTypeSelector<QueryDataType::DOUBLE>::type, 1>::eval(
            thrustDataPtr, numbytes, columnName, buf, dataLayout, keyCol, invalid_key_, Fargs...);
        break;
      case QueryDataType::UINT64:
        results_ = Functor<QueryDataTypeSelector<QueryDataType::UINT64>::type, 1>::eval(
            thrustDataPtr, numbytes, columnName, buf, dataLayout, keyCol, invalid_key_, Fargs...);
        break;
      case QueryDataType::INT64:
        results_ = Functor<QueryDataTypeSelector<QueryDataType::INT64>::type, 1>::eval(
            thrustDataPtr, numbytes, columnName, buf, dataLayout, keyCol, invalid_key_, Fargs...);
        break;
      default:
        throw std::runtime_error("Cannot run a valid thrust aggregation on attribute \"" + columnName + "\" of type " +
                                 to_string(columnDataType));
    }
  }

  static void checkSingleValueResults(const AggDataList& r) {
    CHECK_EQ(r.size(), 1);
    CHECK(r[0] != nullptr);
  }

  static void checkSingleValueResultsForMerge(const AggDataList& r1, const AggDataList& r2) {
    CHECK_EQ(r1.size(), 1);
    CHECK_EQ(r2.size(), r1.size());
    CHECK(r1[0] != nullptr);
    CHECK(r2[0] != nullptr);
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

  virtual void initWithEmptyData() = 0;
};

class ThrustSumOpEvaluator : public ThrustOpEvaluator {
 public:
  void merge(const OpEvaluator& op) override final {
    const auto& op_results = op.getResults();
    checkSingleValueResultsForMerge(results_, op_results);
    *(results_[0]) += *(op_results[0]);
  }

 protected:
  ThrustSumOpEvaluator(const int64_t invalid_key) : ThrustOpEvaluator(invalid_key) {}

 private:
  static void validateData(const AggDataList& data) {
    checkSingleValueResults(data);
    CHECK(!data[0]->isVector());
  }
  void initWithEmptyData() final { results_ = {std::make_shared<AnyDataType>(QueryDataType::INT, 0)}; }

  friend class OpEvaluator;
  friend class ThrustOpEvaluator;
};

}  // namespace thrust
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_THRUST_QUERYDATATHRUSTAGGREGATOR_H_
