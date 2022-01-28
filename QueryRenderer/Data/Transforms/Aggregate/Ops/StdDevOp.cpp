#include "QueryRenderer/Data/Transforms/Aggregate/Ops/StdDevOp.h"

#include "QueryRenderer/Data/Transforms/Aggregate/AggError.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/VarianceOp.h"
#include "QueryRenderer/Utils/TypeUtils.h"

namespace QueryRenderer {

OpEvaluatorShPtr StdDevOp::Evaluator::create(
    const StdDevOp* parent_xform_op,
    const XformOp::EvaluatedDepOpMap& dependency_results,
    const std::string& variance_attr,
    const bool is_pop) {
  auto eval_op = std::make_shared<Evaluator>(parent_xform_op, is_pop);

  auto variance_itr = dependency_results.find(variance_attr);
  CHECK(variance_itr != dependency_results.end());

  // NOTE: not checking that varresult are defined
  // because the getResult() call does that
  CHECK(variance_itr->second->getOpType() == VarianceOp::operatorType(is_pop));
  auto const& var_result = variance_itr->second->getResults();
  CHECK_EQ(var_result.size(), 1u);
  CHECK(var_result[0]);

  switch (var_result[0]->getType()) {
    case QueryDataType::FLOAT: {
      float var = var_result[0]->getVal<float>();
      if (isNullValue(var)) {
        eval_op->results_ = {std::make_shared<AnyDataType>(QueryDataType::FLOAT, var)};
        break;
      }
      float val = 0.0f;
      LOG_IF(WARNING, var < 0.0)
          << "Attempting to calculate a stddev with a variance < 0 for operator "
          << std::string(*parent_xform_op);
      if (var > 0) {
        val = sqrt(var);
      }
      eval_op->results_ = {std::make_shared<AnyDataType>(QueryDataType::FLOAT, val)};
      break;
    }
    case QueryDataType::DOUBLE: {
      double var = var_result[0]->getVal<double>();
      if (isNullValue(var)) {
        eval_op->results_ = {std::make_shared<AnyDataType>(QueryDataType::DOUBLE, var)};
        break;
      }
      double val = 0.0f;
      LOG_IF(WARNING, var < 0.0)
          << "Attempting to calculate a stddev with a variance < 0 for operator "
          << std::string(*parent_xform_op);
      if (var > 0) {
        val = sqrt(var);
      }
      eval_op->results_ = {std::make_shared<AnyDataType>(QueryDataType::DOUBLE, val)};
      break;
    }
    default:
      throw std::runtime_error("Data of type " + to_string(var_result[0]->getType()) +
                               ". Only floats & doubles are currently supported for "
                               "calculating standard deviation.");
  }

  return eval_op;
}

SQLTypeInfo StdDevOp::getOutputType() const {
  return getFloatEquivalentType(AggOp::getOutputType());
}

const XformOp::EvalResult StdDevOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  try {
    return {true,
            Evaluator::create(this,
                              dependency_results,
                              dep_outputs.at(XformOp::serializeOpType(OpType::kVariance)),
                              is_pop_)};
  } catch (...) {
    LOG_AGG_INFO_AND_THROW(*this);
  }
  return {true, nullptr};
}

/*********************** dependency info ***********************/
const XformOp::DepOpDefsMap StdDevOp::dep_outputs = {
    {XformOp::serializeOpType(OpType::kVariance), "varval"}};

XformOp::DepOpInfoMap StdDevOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, dep_outputs);
}

void StdDevOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, dep_outputs, dependent_ops_, op);
}

const XformOp::DepOpMap* StdDevOp::getDependencyOps(const std::string* op_type) const {
  auto op = OpType::kMaxOpType;
  std::vector<AnyDataType> args;
  if (op_type) {
    std::tie(op, args) = XformOp::deserializeOperatorAndProps(*op_type);
  }
  CHECK_EQ(args.size(), 0u);
  if (!op_type || op == OpType::kVariance) {
    auto const& output = dep_outputs.at(XformOp::serializeOpType(OpType::kVariance));
    if (dependent_ops_.find(output) == dependent_ops_.end()) {
      CHECK(dependent_ops_
                .try_emplace(
                    output,
                    std::make_shared<VarianceOp>(
                        parent_xform_.lock(), getInputInfo(), visited_inputs_, is_pop_))
                .second);
    }
  }
  return &dependent_ops_;
}

}  // namespace QueryRenderer
