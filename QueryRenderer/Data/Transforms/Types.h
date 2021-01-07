#pragma once

#include <future>
#include <memory>

#include "QueryRenderer/Data/Transforms/Enums.h"
#include "QueryRenderer/Interface/AggDataTypes.h"
#include "QueryRenderer/Interop/LayoutAttrInfo.h"

#ifndef __CUDACC__
// if we're doing an nvcc build, avoid the thrift types
#include "gen-cpp/omnisci_types.h"
#endif  // __CUDACC__

namespace QueryRenderer {

class OpEmptyDataError : public std::runtime_error {
 public:
  OpEmptyDataError(const std::string& details) : std::runtime_error(details) {}
};

class BaseXform;
using XformShPtr = std::shared_ptr<BaseXform>;
using XformWkPtr = std::weak_ptr<BaseXform>;

class AggXform;
using AggXformShPtr = std::shared_ptr<AggXform>;

class XformOp;
using XformOpWkPtr = std::weak_ptr<XformOp>;
using XformOpShPtr = std::shared_ptr<XformOp>;

class AggOp;
using AggOpShPtr = std::shared_ptr<AggOp>;

class OpEvaluator;
using OpEvaluatorShPtr = std::shared_ptr<OpEvaluator>;

// this needs to be specialized for every op that inherits from XformOp
template <OpType opType>
struct OpSelector {
  using type = void;
};

class OpEvaluator {
 public:
  virtual ~OpEvaluator() = default;

  const AggDataList& getResults() const;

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
  static OpEvaluatorShPtr createEmptyEvaluator(const XformOpClass* parent_xform_op,
                                               const LayoutAttrInfo& input) {
    auto rtn = std::make_shared<typename XformOpClass::Evaluator>(parent_xform_op);
    auto const data_type = LayoutAttrInfo::getTypeFromLayoutAttr(input);
    rtn->initWithEmptyData(data_type);
    return rtn;
  }

  template <class XformOpClass>
  static OpEvaluatorShPtr createNullEvaluator(const XformOpClass* parent_xform_op,
                                              const LayoutAttrInfo& input) {
    auto rtn = std::make_shared<typename XformOpClass::Evaluator>(parent_xform_op);
    auto data_type = LayoutAttrInfo::getTypeFromLayoutAttr(input);
    if (data_type == QueryDataType::INT64 && input.type_info.is_decimal()) {
      data_type = QueryDataType::DOUBLE;
    }
    rtn->initWithNullData(data_type);
    return rtn;
  }

  template <class XformOpClass, typename... Targs>
  static OpEvaluatorShPtr createEvaluatorFromData(const XformOpClass* parent_xform_op,
                                                  const AggDataList& data,
                                                  Targs&&... Fargs) {
    CHECK(data.size());
    XformOpClass::Evaluator::validateData(data);
    auto rtn =
        std::make_shared<typename XformOpClass::Evaluator>(parent_xform_op, Fargs...);
    rtn->results_ = data;
    return rtn;
  }

  virtual void merge(const OpEvaluator& op);
  virtual OpType getOpType() const = 0;

 protected:
  OpEvaluator(const XformOp* parent_xform_op);
  AggDataList results_;
  const XformOp*
      parent_xform_op_;  // currently unused, but could be useful at some point, so it's
                         // available. Do note that this can be a nullptr as an
                         // OpEvaluator can be created when merging distributed results in
                         // the aggregator, in which case a parent_xform_op is not defined
};

}  // namespace QueryRenderer
