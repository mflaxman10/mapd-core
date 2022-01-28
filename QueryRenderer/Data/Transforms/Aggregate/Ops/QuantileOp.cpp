#include "QueryRenderer/Data/Transforms/Aggregate/Ops/QuantileOp.h"

#include "QueryRenderer/Data/Transforms/Aggregate/AggError.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/DistinctHistogramOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/QuantileOpEvaluator.h"
#include "QueryRenderer/Utils/TypeUtils.h"

namespace QueryRenderer {

namespace {

inline std::string get_default_dep_name() {
  return "distincthistogramval";
}

std::string serialize_deps_from_props(const QuantileOp::Props& props) {
  std::stringstream ss;
  DistinctHistogramOp::serializeFromProps(ss, props);
  return ss.str();
}

}  // namespace

QuantileOp::QuantileOp(const XformShPtr& parent_xform,
                       const LayoutAttrInfo& input_info,
                       const VisitedInputsSetShPtr& visited_inputs,
                       const uint16_t num_quantiles,
                       const bool include_extrema,
                       const bool approximate,
                       const size_t num_bins)
    : AggDepOp(parent_xform, input_info, visited_inputs, true)
    , is_median_{false}
    , props_{num_quantiles, include_extrema, approximate, num_bins}
    , dep_outputs_{{{serialize_deps_from_props(props_), get_default_dep_name()}}} {
  validateInputs();
  validateInputBuffers();
}

QuantileOp::QuantileOp(const XformShPtr& parent_xform,
                       const LayoutAttrInfo& input_info,
                       const VisitedInputsSetShPtr& visited_inputs,
                       const bool approximate,
                       const size_t num_bins)
    : AggDepOp(parent_xform, input_info, visited_inputs, true)
    , is_median_{true}
    , props_{2, false, approximate, num_bins}
    , dep_outputs_{{{serialize_deps_from_props(props_), get_default_dep_name()}}} {
  validateInputs();
  validateInputBuffers();
}

QuantileOp::QuantileOp(const XformShPtr& parent_xform,
                       const LayoutAttrInfo& input_info,
                       const VisitedInputsSetShPtr& visited_inputs,
                       const JSONLocation& json_loc)
    : QuantileOp(parent_xform,
                 input_info,
                 visited_inputs,
                 Props::getNumQuantilesFromJSONObj(json_loc),
                 Props::getIncludeExtremaFromJSONObj(json_loc),
                 DistinctHistogramOp::Props::getApproximateFromJSONObj(json_loc),
                 DistinctHistogramOp::Props::getNumBinsFromJSONObj(json_loc)) {}

SQLTypeInfo QuantileOp::getOutputType() const {
  // NOTE: median is a floating-pt value to properly handle the case
  // where there is an even number of values to compute the median
  return getFloatEquivalentType(AggOp::getOutputType());
}

const XformOp::EvalResult QuantileOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  try {
    CHECK_EQ(dep_outputs_.size(), 1u);
    auto const itr = dep_outputs_.begin();
    return {
        true,
        Evaluator::create(this, getDataMgr(), dependency_results, itr->second, props_)};
  } catch (...) {
    LOG_AGG_INFO_AND_THROW(*this);
  }
  return {true, nullptr};
}

void QuantileOp::serializePropsFromJSONObj(std::stringstream& ss,
                                           const JSONLocation& json_loc) {
  Props props(json_loc);
  props.serialize(ss);
}

/******************** dependency info ******************/
XformOp::DepOpInfoMap QuantileOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, dep_outputs_);
}

void QuantileOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, dep_outputs_, dependent_ops_, op);
}

const XformOp::DepOpMap* QuantileOp::getDependencyOps(const std::string* op_type) const {
  auto op = OpType::kMaxOpType;
  std::vector<AnyDataType> args;
  if (op_type) {
    std::tie(op, args) = XformOp::deserializeOperatorAndProps(*op_type);
    auto const dep_outputs = dep_outputs_;
    CHECK(dep_outputs.find(*op_type) != dep_outputs.end());
    CHECK_EQ(args.size(), 2u);
    CHECK_EQ(props_.approximate, args[0].getVal<bool>());
    CHECK_EQ(props_.num_bins, args[1].getVal<size_t>());
  }
  if (!op_type || op == OpType::kDistinctHistogram) {
    auto const output = get_default_dep_name();
    if (dependent_ops_.find(output) == dependent_ops_.end()) {
      CHECK(dependent_ops_
                .try_emplace(output,
                             std::make_shared<DistinctHistogramOp>(parent_xform_.lock(),
                                                                   getInputInfo(),
                                                                   visited_inputs_,
                                                                   props_.approximate,
                                                                   props_.num_bins))
                .second);
    }
  }
  return &dependent_ops_;
}

}  // namespace QueryRenderer
