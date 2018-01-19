#ifndef QUERYRENDERER_DATA_TRANSFORM_TYPES_H_
#define QUERYRENDERER_DATA_TRANSFORM_TYPES_H_

#include <memory>
#include <future>
#include "../../Utils/AnyDataType.h"

namespace QueryRenderer {

class BaseXform;
typedef std::shared_ptr<BaseXform> XformShPtr;

class AggXform;
typedef std::shared_ptr<AggXform> AggXformShPtr;

class XformOp;
typedef std::weak_ptr<XformOp> XformOpWkPtr;
typedef std::shared_ptr<XformOp> XformOpShPtr;

class AggOp;
typedef std::shared_ptr<AggOp> AggOpShPtr;

class OpEvaluator;
typedef std::shared_ptr<OpEvaluator> OpEvaluatorShPtr;

class OpEvaluator {
 public:
  virtual ~OpEvaluator() {}

  std::shared_ptr<AnyDataType> getResult() const {
    CHECK(result_);
    return result_;
  }

  static OpEvaluatorShPtr mergeThreads(std::vector<std::future<OpEvaluatorShPtr>>& thread_data) {
    auto elemitr = thread_data.begin();
    auto op_eval = elemitr->get();
    while (++elemitr != thread_data.end()) {
      auto gpu_op_eval = elemitr->get();
      CHECK(gpu_op_eval);
      op_eval->merge(*gpu_op_eval);
    }
    return op_eval;
  }

  virtual void merge(const OpEvaluator& op) { CHECK(false) << "distributed merging for operator is unsupported."; }

 protected:
  OpEvaluator() {}
  std::shared_ptr<AnyDataType> result_;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_DATA_TRANSFORM_TYPES_H_
