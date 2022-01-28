#include "QueryRenderer/Data/Transforms/Aggregate/Ops/VarianceOp.h"

#include "QueryRenderer/Data/Transforms/Aggregate/AggError.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/SqDiffSumOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/ValidOp.h"
#include "QueryRenderer/Utils/TypeUtils.h"

namespace QueryRenderer {

OpEvaluatorShPtr VarianceOp::Evaluator::create(
    const VarianceOp* parent_xform_op,
    const XformOp::EvaluatedDepOpMap& dependency_results,
    const std::string& count_attr,
    const std::string& sq_diff_sum_attr,
    // if true, calculate population variance, otherwise sample variance
    const bool is_pop) {
  auto op = std::make_shared<Evaluator>(parent_xform_op, is_pop);

  auto cnt_itr = dependency_results.find(count_attr);
  auto sum_itr = dependency_results.find(sq_diff_sum_attr);
  CHECK(cnt_itr != dependency_results.end());
  CHECK(sum_itr != dependency_results.end());

  // NOTE: not checking that cntresult/sumresult are defined
  // because the getResult() call does that
  auto const& cnt_result = cnt_itr->second->getResults();
  auto const& sum_result = sum_itr->second->getResults();
  CHECK_EQ(cnt_result.size(), sum_result.size());
  CHECK_EQ(cnt_result.size(), 1u);
  CHECK(cnt_result[0]);
  CHECK(sum_result[0]);

  switch (sum_result[0]->getType()) {
    case QueryDataType::INT:
    case QueryDataType::UINT:
    case QueryDataType::FLOAT: {
      auto denom = cnt_result[0]->getVal<float>();
      auto numerator = sum_result[0]->getVal<float>();
      CHECK_NE(denom, getNullValue<float>());
      if (!denom || isNullValue(numerator)) {
        op->results_ = {
            std::make_shared<AnyDataType>(QueryDataType::FLOAT, getNullValue<float>())};
        break;
      }
      if (!is_pop) {
        denom -= 1;
      }
      float val = 0.0f;
      if (denom > 0) {
        val = numerator / denom;
      }
      op->results_ = {std::make_shared<AnyDataType>(QueryDataType::FLOAT, val)};
      break;
    }
    case QueryDataType::INT64:
    case QueryDataType::UINT64:
    case QueryDataType::DOUBLE: {
      auto denom = cnt_result[0]->getVal<double>();
      auto numerator = sum_result[0]->getVal<double>();
      CHECK_NE(denom, getNullValue<double>());
      if (!denom || isNullValue(numerator)) {
        op->results_ = {
            std::make_shared<AnyDataType>(QueryDataType::DOUBLE, getNullValue<double>())};
        break;
      }
      if (!is_pop) {
        denom -= 1;
      }
      double val = 0.0f;
      if (denom > 0) {
        val = numerator / denom;
      }
      op->results_ = {std::make_shared<AnyDataType>(QueryDataType::DOUBLE, val)};
      break;
    }
    default:
      throw std::runtime_error(
          "Data of type " + to_string(sum_result[0]->getType()) +
          ". Only floats & doubles are currently supported for calculating variance.");
  }

  return op;
}

SQLTypeInfo VarianceOp::getOutputType() const {
  return getFloatEquivalentType(AggOp::getOutputType());
}

const XformOp::EvalResult VarianceOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  try {
    return {
        true,
        Evaluator::create(this,
                          dependency_results,
                          dep_outputs.at(XformOp::serializeOpType(OpType::kCountValid)),
                          dep_outputs.at(XformOp::serializeOpType(OpType::kSQDiffSum)),
                          is_pop_)};
  } catch (...) {
    LOG_AGG_INFO_AND_THROW(*this);
  }
  return {true, nullptr};
}

/*********************** dependency info ***********************/
XformOp::DepOpDefsMap VarianceOp::buildDependencyOutputs(
    const LayoutAttrInfo& input_info) {
  DepOpDefsMap rtn = {{XformOp::serializeOpType(OpType::kCountValid), "cntval"},
                      {XformOp::serializeOpType(OpType::kSQDiffSum), "sqdiffsumval"}};
  return rtn;
}

XformOp::DepOpInfoMap VarianceOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, dep_outputs);
}

void VarianceOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, dep_outputs, dependent_ops_, op);
}

const XformOp::DepOpMap* VarianceOp::getDependencyOps(const std::string* op_type) const {
  auto op = OpType::kMaxOpType;
  std::vector<AnyDataType> args;
  if (op_type) {
    std::tie(op, args) = XformOp::deserializeOperatorAndProps(*op_type);
  }
  CHECK_EQ(args.size(), 0u);
  if (!op_type || op == OpType::kCountValid) {
    auto const& output = dep_outputs.at(XformOp::serializeOpType(OpType::kCountValid));
    if (dependent_ops_.find(output) == dependent_ops_.end()) {
      CHECK(dependent_ops_
                .try_emplace(output,
                             std::make_shared<ValidOp>(
                                 parent_xform_.lock(), getInputInfo(), visited_inputs_))
                .second);
    }
  }

  if (!op_type || op == OpType::kSQDiffSum) {
    auto const& output = dep_outputs.at(XformOp::serializeOpType(OpType::kSQDiffSum));
    if (dependent_ops_.find(output) == dependent_ops_.end()) {
      CHECK(dependent_ops_
                .try_emplace(output,
                             std::make_shared<SqDiffSumOp>(
                                 parent_xform_.lock(), getInputInfo(), visited_inputs_))
                .second);
    }
  }

  return &dependent_ops_;
}

}  // namespace QueryRenderer
