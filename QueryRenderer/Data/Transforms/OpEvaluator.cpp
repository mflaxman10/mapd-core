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

void OpEvaluator::merge(const OpEvaluator& op) {
  CHECK(false) << "distributed merging for operator is unsupported.";
}

OpEvaluatorShPtr OpEvaluator::mergeEvaluators(
    std::vector<OpEvaluatorShPtr>& evaluator_data) {
  CHECK(!evaluator_data.empty());
  auto elem_itr = evaluator_data.begin();
  auto op_eval = *elem_itr;
  CHECK(op_eval);
  while (++elem_itr != evaluator_data.end()) {
    CHECK(*elem_itr);
    op_eval->merge(**elem_itr);
  }
  return op_eval;
}

namespace {
template <OpType MyOpType, typename... Targs>
OpEvaluatorShPtr merge_ops(const std::string& evaluator_name,
                           const std::string& data_table_name,
                           const std::string& attr_name,
                           const std::string& op_type,
                           const std::vector<TRenderStepResult>& leaf_render_steps_data,
                           Targs&&... Fargs) {
  std::vector<OpEvaluatorShPtr> ops_to_merge;
  std::transform(
      leaf_render_steps_data.begin(),
      leaf_render_steps_data.end(),
      std::back_inserter(ops_to_merge),
      [&](auto const& leaf_data) {
        return OpEvaluator::createEvaluatorFromData<typename OpSelector<MyOpType>::type>(
            nullptr,
            convert_renderdatum_array_to_anydatatype_array(
                leaf_data.merge_data.at(evaluator_name)
                    .at(data_table_name)
                    .at(attr_name)
                    .at(op_type)),
            Fargs...);
      });
  return OpSelector<MyOpType>::type::Evaluator::mergeEvaluators(ops_to_merge);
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
