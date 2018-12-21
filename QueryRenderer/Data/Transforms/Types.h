#ifndef QUERYRENDERER_DATA_TRANSFORM_TYPES_H_
#define QUERYRENDERER_DATA_TRANSFORM_TYPES_H_

#include <future>
#include <memory>
#include "../../Utils/AnyDataType.h"
#include "../../Utils/CudaUtils.h"
#include "Enums.h"

#ifndef __CUDACC__
// if we're doing an nvcc build, avoid the thrift types
#include "gen-cpp/mapd_types.h"
#endif  // __CUDACC__

namespace QueryRenderer {

class OpEmptyDataError : public std::runtime_error {
 public:
  OpEmptyDataError(const std::string& details) : std::runtime_error(details) {}
};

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

// this needs to be specialized for every op that inherits from XformOp
template <OpType opType>
struct OpSelector {
  using type = void;
};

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
      const std::string& op_type,
      const std::vector<TRenderStepResult>& leaf_render_steps_data);
#endif  // __CUDACC__

  template <class XformOpClass>
  static OpEvaluatorShPtr createEmptyEvaluator(
      const XformOpClass* prnt_xform_op,
      const CudaMappedBuffers::InputInfo& input) {
    std::shared_ptr<typename XformOpClass::Evaluator> rtn(
        new typename XformOpClass::Evaluator(prnt_xform_op));
    const auto dataType = CudaMappedBuffers::InputInfo::getTypeFromInputInfo(input);
    rtn->initWithEmptyData(dataType);
    return rtn;
  }

  template <class XformOpClass>
  static OpEvaluatorShPtr createNullEvaluator(const XformOpClass* prnt_xform_op,
                                              const CudaMappedBuffers::InputInfo& input) {
    std::shared_ptr<typename XformOpClass::Evaluator> rtn(
        new typename XformOpClass::Evaluator(prnt_xform_op));
    const auto dataType = CudaMappedBuffers::InputInfo::getTypeFromInputInfo(input);
    rtn->initWithNullData(dataType);
    return rtn;
  }

  template <class XformOpClass, typename... Targs>
  static OpEvaluatorShPtr createEvaluatorFromData(const XformOpClass* prnt_xform_op,
                                                  const AggDataList& data,
                                                  Targs&&... Fargs) {
    CHECK(data.size());
    XformOpClass::Evaluator::validateData(data);
    std::shared_ptr<typename XformOpClass::Evaluator> rtn(
        new typename XformOpClass::Evaluator(prnt_xform_op, Fargs...));
    rtn->results_ = data;
    return rtn;
  }

  virtual void merge(const OpEvaluator& op) {
    CHECK(false) << "distributed merging for operator is unsupported.";
  }
  virtual OpType getOpType() const = 0;

 protected:
  OpEvaluator(const XformOp* prnt_xform_op) : prnt_xform_op_(prnt_xform_op) {}
  AggDataList results_;
  const XformOp*
      prnt_xform_op_;  // currently unused, but could be useful at some point, so it's
                       // available. Do note that this can be a nullptr as an OpEvaluator
                       // can be created when merging distributed results in the
                       // aggregator, in which case a prnt_xform_op is not defined
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_DATA_TRANSFORM_TYPES_H_
