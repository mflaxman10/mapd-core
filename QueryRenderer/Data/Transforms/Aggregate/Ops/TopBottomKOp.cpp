#include "QueryRenderer/Data/Transforms/Aggregate/Ops/TopBottomKOp.h"

#include "QueryRenderer/Data/Transforms/Aggregate/EvaluateUtils.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/DistinctHistogramOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/ValidateUtils.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/DistinctHistogramOpEvaluator.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/TopBottomKOpEvaluator.h"
#include "QueryRenderer/Data/Transforms/BaseXform.h"

namespace QueryRenderer {

void TopBottomKOp::validateInputs() const {
  auto const parent_xform = parent_xform_.lock();
  CHECK(parent_xform);
  auto in_data = parent_xform->getInputDataTable();
  CHECK(in_data);
  ValidateUtils::validateNumOrDictEncodedStrInput(in_data, inputs_, this);
}

const XformOp::EvalResult TopBottomKOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  auto distinct_hist_itr = dependency_results.find(
      dep_outputs.at(XformOp::serializeOpType(OpType::kDistinctHistogram)));
  CHECK(distinct_hist_itr != dependency_results.end());

  auto op_evaluator = std::make_shared<Evaluator>(this, asc_, k_);
  return EvaluateUtils::evaluateThrustOperatorFromDepResults(*this,
                                                             *op_evaluator,
                                                             parent_xform_.lock(),
                                                             inputs_,
                                                             getDataMgr(),
                                                             getRenderContextNonConst(),
                                                             evaluator_name,
                                                             false,
                                                             distinct_hist_itr->second);
}

AggDataList TopBottomKOp::createEmptyData(const QueryDataType data_type) {
  return ThrustOpEvaluatorUtils::createEmptyVectorType(data_type);
}

AggDataList TopBottomKOp::createNullData(const QueryDataType data_type) {
  return createEmptyData(data_type);
}

AggDataList TopBottomKOp::flattenResults(std::vector<AggDataList>&&) {
  THROW_RUNTIME_EX("TopK/BottomK merging is to be implemented.");
  return {};
}

/********************* dependency info ********************/
const XformOp::DepOpDefsMap TopBottomKOp::dep_outputs = {
    {XformOp::serializeOpType(OpType::kDistinctHistogram), "distincthistogramval"}};

XformOp::DepOpInfoMap TopBottomKOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, dep_outputs);
}

void TopBottomKOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, dep_outputs, dependent_ops_, op);
}

const XformOp::DepOpMap* TopBottomKOp::getDependencyOps(
    const std::string* op_type) const {
  auto op = OpType::kMaxOpType;
  std::vector<AnyDataType> args;
  if (op_type) {
    std::tie(op, args) = XformOp::deserializeOperatorAndProps(*op_type);
  }
  CHECK_EQ(args.size(), 0u);
  if (!op_type || op == OpType::kDistinctHistogram) {
    auto const& output =
        dep_outputs.at(XformOp::serializeOpType(OpType::kDistinctHistogram));
    if (dependent_ops_.find(output) == dependent_ops_.end()) {
      CHECK(dependent_ops_
                .try_emplace(
                    output,
                    std::make_shared<DistinctHistogramOp>(
                        parent_xform_.lock(), getInputInfo(), visited_inputs_, false))
                .second);
    }
  }
  return &dependent_ops_;
}

}  // namespace QueryRenderer
