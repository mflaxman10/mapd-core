#include "Types.h"
#include "OpSelector.h"
#include "../../ThriftUtils.h"

namespace QueryRenderer {

OpEvaluatorShPtr OpEvaluator::mergeEvaluators(std::vector<OpEvaluatorShPtr>& evaluator_data) {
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
template <OpType MyOpType>
OpEvaluatorShPtr mergeOps(const std::string& evaluator_name,
                          const std::string& data_table_name,
                          const std::string& attr_name,
                          const std::vector<TRenderStepResult>& leaf_render_steps_data) {
  std::vector<OpEvaluatorShPtr> ops_to_merge;
  std::transform(leaf_render_steps_data.begin(),
                 leaf_render_steps_data.end(),
                 std::back_inserter(ops_to_merge),
                 [&evaluator_name, &data_table_name, &attr_name](const auto& leaf_data) {
                   return OpEvaluator::createEvaluatorFromData<typename OpSelector<MyOpType>::type::Evaluator>(
                       convert_renderdatum_array_to_anydatatype_array(leaf_data.merge_data.at(evaluator_name)
                                                                          .at(data_table_name)
                                                                          .at(attr_name)
                                                                          .at(static_cast<int>(MyOpType))));
                 });
  return OpSelector<MyOpType>::type::Evaluator::mergeEvaluators(ops_to_merge);
}

}  // namespace

std::vector<TRenderDatum> OpEvaluator::mergeDistributedRenderStepOp(
    const std::string& evaluator_name,
    const std::string& data_table_name,
    const std::string& attr_name,
    const OpType op_type,
    const std::vector<TRenderStepResult>& leaf_render_steps_data) {
  OpEvaluatorShPtr merged_op;
  switch (op_type) {
    case OpType::COUNT:
      merged_op = mergeOps<OpType::COUNT>(evaluator_name, data_table_name, attr_name, leaf_render_steps_data);
      break;
    case OpType::COUNT_VALID:
      merged_op = mergeOps<OpType::COUNT_VALID>(evaluator_name, data_table_name, attr_name, leaf_render_steps_data);
      break;
    case OpType::COUNT_MISSING:
      merged_op = mergeOps<OpType::COUNT_MISSING>(evaluator_name, data_table_name, attr_name, leaf_render_steps_data);
      break;
    case OpType::SUM:
      merged_op = mergeOps<OpType::SUM>(evaluator_name, data_table_name, attr_name, leaf_render_steps_data);
      break;
    case OpType::SQDIFFSUM:
      merged_op = mergeOps<OpType::SQDIFFSUM>(evaluator_name, data_table_name, attr_name, leaf_render_steps_data);
      break;
    case OpType::MIN:
      merged_op = mergeOps<OpType::MIN>(evaluator_name, data_table_name, attr_name, leaf_render_steps_data);
      break;
    case OpType::MAX:
      merged_op = mergeOps<OpType::MAX>(evaluator_name, data_table_name, attr_name, leaf_render_steps_data);
      break;
    case OpType::DISTINCT:
      merged_op = mergeOps<OpType::DISTINCT>(evaluator_name, data_table_name, attr_name, leaf_render_steps_data);
      break;
    case OpType::DISTINCT_HISTOGRAM:
      merged_op =
          mergeOps<OpType::DISTINCT_HISTOGRAM>(evaluator_name, data_table_name, attr_name, leaf_render_steps_data);
      break;
    default:
      CHECK(false);
  }

  CHECK(merged_op);
  return convert_anydatatype_array_to_renderdatum_array(merged_op->getResults());
}

}  // namespace QueryRenderer
