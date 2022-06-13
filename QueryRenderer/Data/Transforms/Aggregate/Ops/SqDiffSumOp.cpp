#include "QueryRenderer/Data/Transforms/Aggregate/Ops/SqDiffSumOp.h"

#include "QueryRenderer/Data/Transforms/Aggregate/EvaluateUtils.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/AvgOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/CountOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/SqDiffSumOpEvaluator.h"
#include "QueryRenderer/Utils/TypeUtils.h"

namespace QueryRenderer {

SQLTypeInfo SqDiffSumOp::getOutputType() const {
  return getFloatEquivalentType(AggOp::getOutputType());
}

const XformOp::EvalResult SqDiffSumOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  auto avg_itr =
      dependency_results.find(dep_outputs.at(XformOp::serializeOpType(OpType::kAvg)));
  CHECK(avg_itr != dependency_results.end());
  auto op_evaluator = std::make_shared<Evaluator>(this, avg_itr->second);
  return EvaluateUtils::evaluateThrustOperator(*this,
                                               *op_evaluator,
                                               parent_xform_.lock(),
                                               inputs_,
                                               getDataMgr(),
                                               getRenderContextNonConst(),
                                               evaluator_name,
                                               mapped_buffers,
                                               false);
}

AggDataList SqDiffSumOp::createEmptyData(const QueryDataType data_type) {
  return ThrustOpEvaluatorUtils::createSingularValueFromType(
      getFloatEquivalentType(data_type));
}

AggDataList SqDiffSumOp::createNullData(const QueryDataType data_type) {
  return ThrustOpEvaluatorUtils::createSingularNullFromType(
      getFloatEquivalentType(data_type));
}

void SqDiffSumOp::mergeResults(AggDataList& merged_results,
                               const AggDataList& results_to_merge) {
  CountOp::mergeResults(merged_results, results_to_merge);
}

/*********************** dependency info ***********************/
const XformOp::DepOpDefsMap SqDiffSumOp::dep_outputs = {
    {XformOp::serializeOpType(OpType::kAvg), "avgval"}};

XformOp::DepOpInfoMap SqDiffSumOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, dep_outputs);
}

void SqDiffSumOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, dep_outputs, dependent_ops_, op);
}

const XformOp::DepOpMap* SqDiffSumOp::getDependencyOps(const std::string* op_type) const {
  auto op = OpType::kMaxOpType;
  std::vector<AnyDataType> args;
  if (op_type) {
    std::tie(op, args) = XformOp::deserializeOperatorAndProps(*op_type);
  }
  CHECK_EQ(args.size(), 0u);
  if (!op_type || op == OpType::kAvg) {
    auto const& output = dep_outputs.at(XformOp::serializeOpType(OpType::kAvg));
    if (dependent_ops_.find(output) == dependent_ops_.end()) {
      CHECK(dependent_ops_
                .try_emplace(output,
                             std::make_shared<AvgOp>(
                                 parent_xform_.lock(), getInputInfo(), visited_inputs_))
                .second);
    }
  }

  return &dependent_ops_;
}

}  // namespace QueryRenderer
