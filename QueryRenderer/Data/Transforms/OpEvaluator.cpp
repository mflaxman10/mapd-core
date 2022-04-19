#include "QueryRenderer/Data/Transforms/OpEvaluator.h"

#include "QueryRenderer/Data/Transforms/Aggregate/AggXformOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/AvgOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/CountDistinctOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/CountOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/DistinctHistogramOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/DistinctOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/MinMaxOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/MissingOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/QuantileOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/SqDiffSumOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/StdDevOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/SumOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/TopBottomKOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/ValidOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/VarianceOp.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/CountOpEvaluator.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/DistinctHistogramOpEvaluator.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/DistinctOpEvaluator.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/MinMaxOpEvaluator.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/MissingOpEvaluator.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/QuantileOpEvaluator.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/SqDiffSumOpEvaluator.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/SumOpEvaluator.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/TopBottomKOpEvaluator.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ValidOpEvaluator.h"
#include "QueryRenderer/ThriftUtils.h"

namespace QueryRenderer {

OpEvaluator::OpEvaluator(const XformOp* parent_xform_op)
    : parent_xform_op_{parent_xform_op} {}

const AggDataList& OpEvaluator::getResults() const {
  CHECK(results_.size());
  return results_;
}

void OpEvaluator::initWithCopyOfResults(AggDataList results) {
  takeOwnershipOfResults(std::move(results));
}

void OpEvaluator::takeOwnershipOfResults(AggDataList&& results) {
  CHECK_EQ(results_.size(), 0u);
  CHECK_GT(results.size(), 0u);

  results_ = std::move(results);
  validateResults();
}

void OpEvaluator::mergeResults(const AggDataList& result) {
  CHECK(false) << "mergeResults() not overwritten: " << getOpType();
}

void OpEvaluator::mergeAndApplyResults(std::vector<AggDataList>&& evaluator_results) {
  // results vector will be destroyed on exit. All results should have been merged into
  // the operator at that point.
  auto local_results = std::move(evaluator_results);
  CHECK_GT(local_results.size(), 0u);
  auto results_itr = local_results.begin();
  takeOwnershipOfResults(std::move(*results_itr));
  while (++results_itr != local_results.end()) {
    mergeResults(*results_itr);
  }
}

namespace {
template <OpType MyOpType, typename... Targs>
OpEvaluatorShPtr merge_ops(const std::string& evaluator_name,
                           const std::string& data_table_name,
                           const std::string& attr_name,
                           const std::string& op_type,
                           const std::vector<TRenderStepResult>& leaf_render_steps_data,
                           Targs&&... Fargs) {
  using OperatorEvaluator = typename OpSelector<MyOpType>::type::Evaluator;
  std::vector<AggDataList> op_results_to_merge;
  auto op = std::make_shared<OperatorEvaluator>(nullptr, Fargs...);
  std::transform(leaf_render_steps_data.begin(),
                 leaf_render_steps_data.end(),
                 std::back_inserter(op_results_to_merge),
                 [&](auto const& leaf_data) {
                   return convert_renderdatum_array_to_anydatatype_array(
                       leaf_data.merge_data.at(evaluator_name)
                           .at(data_table_name)
                           .at(attr_name)
                           .at(op_type));
                 });
  op->mergeAndApplyResults(std::move(op_results_to_merge));
  return op;
}

}  // namespace

std::vector<TRenderDatum> OpEvaluator::mergeDistributedRenderStepOp(
    const std::string& evaluator_name,
    const std::string& data_table_name,
    const std::string& attr_name,
    const std::string& op_type,
    const std::vector<TRenderStepResult>& leaf_render_steps_data) {
  OpEvaluatorShPtr merged_op;
  auto const [type, args] = XformOp::deserializeOperatorAndProps(op_type);
  switch (type) {
    case OpType::kCount:
      CHECK_EQ(args.size(), 0u);
      merged_op = merge_ops<OpType::kCount>(
          evaluator_name, data_table_name, attr_name, op_type, leaf_render_steps_data);
      break;
    case OpType::kCountValid:
      CHECK_EQ(args.size(), 0u);
      merged_op = merge_ops<OpType::kCountValid>(
          evaluator_name, data_table_name, attr_name, op_type, leaf_render_steps_data);
      break;
    case OpType::kCountMissing:
      CHECK_EQ(args.size(), 0u);
      merged_op = merge_ops<OpType::kCountMissing>(
          evaluator_name, data_table_name, attr_name, op_type, leaf_render_steps_data);
      break;
    case OpType::kSum:
      CHECK_EQ(args.size(), 0u);
      merged_op = merge_ops<OpType::kSum>(
          evaluator_name, data_table_name, attr_name, op_type, leaf_render_steps_data);
      break;
    case OpType::kSQDiffSum:
      CHECK_EQ(args.size(), 0u);
      merged_op = merge_ops<OpType::kSQDiffSum>(
          evaluator_name, data_table_name, attr_name, op_type, leaf_render_steps_data);
      break;
    case OpType::kMin:
      CHECK_EQ(args.size(), 0u);
      merged_op = merge_ops<OpType::kMin>(
          evaluator_name, data_table_name, attr_name, op_type, leaf_render_steps_data);
      break;
    case OpType::kMax:
      CHECK_EQ(args.size(), 0u);
      merged_op = merge_ops<OpType::kMax>(
          evaluator_name, data_table_name, attr_name, op_type, leaf_render_steps_data);
      break;
    case OpType::kDistinct:
      CHECK_EQ(args.size(), 0u);
      merged_op = merge_ops<OpType::kDistinct>(
          evaluator_name, data_table_name, attr_name, op_type, leaf_render_steps_data);
      break;
    case OpType::kDistinctHistogram:
      merged_op = merge_ops<OpType::kDistinctHistogram>(evaluator_name,
                                                        data_table_name,
                                                        attr_name,
                                                        op_type,
                                                        leaf_render_steps_data,
                                                        args);
      break;
    case OpType::kAvg:
    case OpType::kVariance:
    case OpType::kVarianceP:
    case OpType::kStdDev:
    case OpType::kStdDevP:
    case OpType::kCountDistinct:
    case OpType::kMedian:
    case OpType::kQuantile:
    case OpType::kTopK:
    case OpType::kBottomK:
    case OpType::kNonClientFacingSeparator:
    case OpType::kFormula:
    case OpType::kMaxOpType:
      CHECK(false);
  }

  CHECK(merged_op);
  return convert_anydatatype_array_to_renderdatum_array(merged_op->getResults());
}

}  // namespace QueryRenderer
