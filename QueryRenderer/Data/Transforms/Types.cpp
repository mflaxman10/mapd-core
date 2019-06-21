#include "Types.h"
#include "../../ThriftUtils.h"
#include "AggXformOp.h"

namespace QueryRenderer {

OpEvaluator::OpEvaluator(const XformOp* prnt_xform_op) : prnt_xform_op_(prnt_xform_op) {}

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
  auto elemitr = evaluator_data.begin();
  auto op_eval = *elemitr;
  CHECK(op_eval);
  while (++elemitr != evaluator_data.end()) {
    CHECK(*elemitr);
    op_eval->merge(**elemitr);
  }
  return op_eval;
}

namespace {
template <OpType MyOpType, typename... Targs>
OpEvaluatorShPtr mergeOps(const std::string& evaluator_name,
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
      [&](const auto& leaf_data) {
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
  OpType type;
  std::vector<AnyDataType> args;
  std::tie(type, args) = XformOp::deserializeOperatorAndProps(op_type);
  switch (type) {
    case OpType::COUNT:
      CHECK_EQ(args.size(), 0u);
      merged_op = mergeOps<OpType::COUNT>(
          evaluator_name, data_table_name, attr_name, op_type, leaf_render_steps_data);
      break;
    case OpType::COUNT_VALID:
      CHECK_EQ(args.size(), 0u);
      merged_op = mergeOps<OpType::COUNT_VALID>(
          evaluator_name, data_table_name, attr_name, op_type, leaf_render_steps_data);
      break;
    case OpType::COUNT_MISSING:
      CHECK_EQ(args.size(), 0u);
      merged_op = mergeOps<OpType::COUNT_MISSING>(
          evaluator_name, data_table_name, attr_name, op_type, leaf_render_steps_data);
      break;
    case OpType::SUM:
      CHECK_EQ(args.size(), 0u);
      merged_op = mergeOps<OpType::SUM>(
          evaluator_name, data_table_name, attr_name, op_type, leaf_render_steps_data);
      break;
    case OpType::SQDIFFSUM:
      CHECK_EQ(args.size(), 0u);
      merged_op = mergeOps<OpType::SQDIFFSUM>(
          evaluator_name, data_table_name, attr_name, op_type, leaf_render_steps_data);
      break;
    case OpType::MIN:
      CHECK_EQ(args.size(), 0u);
      merged_op = mergeOps<OpType::MIN>(
          evaluator_name, data_table_name, attr_name, op_type, leaf_render_steps_data);
      break;
    case OpType::MAX:
      CHECK_EQ(args.size(), 0u);
      merged_op = mergeOps<OpType::MAX>(
          evaluator_name, data_table_name, attr_name, op_type, leaf_render_steps_data);
      break;
    case OpType::DISTINCT:
      CHECK_EQ(args.size(), 0u);
      merged_op = mergeOps<OpType::DISTINCT>(
          evaluator_name, data_table_name, attr_name, op_type, leaf_render_steps_data);
      break;
    case OpType::DISTINCT_HISTOGRAM:
      merged_op = mergeOps<OpType::DISTINCT_HISTOGRAM>(evaluator_name,
                                                       data_table_name,
                                                       attr_name,
                                                       op_type,
                                                       leaf_render_steps_data,
                                                       args);
      break;
    case OpType::AVG:
    case OpType::VARIANCE:
    case OpType::VARIANCEP:
    case OpType::STDDEV:
    case OpType::STDDEVP:
    case OpType::COUNTDISTINCT:
    case OpType::MEDIAN:
    case OpType::QUANTILE:
    case OpType::TOPK:
    case OpType::BOTTOMK:
    case OpType::NON_CLIENT_FACING_SEPARATOR:
    case OpType::FORMULA:
    case OpType::MAX_OP_TYPE:
      CHECK(false);
  }

  CHECK(merged_op);
  return convert_anydatatype_array_to_renderdatum_array(merged_op->getResults());
}

}  // namespace QueryRenderer
