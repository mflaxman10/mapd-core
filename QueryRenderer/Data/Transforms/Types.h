#ifndef QUERYRENDERER_DATA_TRANSFORM_TYPES_H_
#define QUERYRENDERER_DATA_TRANSFORM_TYPES_H_

#include <memory>
#include <future>
#include "../../Utils/AnyDataType.h"
#include "Enums.h"

#ifndef __CUDACC__
// if we're doing an nvcc build, avoid the thrift types
#include "gen-cpp/mapd_types.h"
#endif  // __CUDACC__

namespace QueryRenderer {

class BaseXform;
typedef std::shared_ptr<BaseXform> XformShPtr;
typedef std::weak_ptr<BaseXform> XformWkPtr;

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

  const AggDataList& getResults() const {
    CHECK(results_.size());
    return results_;
  }

  static OpEvaluatorShPtr mergeEvaluators(std::vector<OpEvaluatorShPtr>& evaluator_data);

#ifndef __CUDACC__
  // if we're doing an nvcc build, avoid the thrift types
  static std::vector<TRenderDatum> mergeDistributedRenderStepOp(
      const std::string& evaluator_name,
      const std::string& data_table_name,
      const std::string& attr_name,
      const OpType op_type,
      const std::vector<TRenderStepResult>& leaf_render_steps_data);
#endif  // __CUDACC__

  template <class EvaluatorClass>
  static OpEvaluatorShPtr createEmptyEvaluator() {
    std::shared_ptr<EvaluatorClass> rtn(new EvaluatorClass());
    rtn->initWithEmptyData();
    return rtn;
  }

  template <class EvaluatorClass>
  static OpEvaluatorShPtr createEvaluatorFromData(const AggDataList& data) {
    CHECK(data.size());
    EvaluatorClass::validateData(data);
    std::shared_ptr<EvaluatorClass> rtn(new EvaluatorClass());
    rtn->results_ = data;
    return rtn;
  }

  virtual void merge(const OpEvaluator& op) { CHECK(false) << "distributed merging for operator is unsupported."; }

 protected:
  OpEvaluator() {}
  AggDataList results_;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_DATA_TRANSFORM_TYPES_H_
