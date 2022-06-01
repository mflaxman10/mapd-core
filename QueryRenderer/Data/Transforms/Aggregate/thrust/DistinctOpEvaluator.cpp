#include "QueryRenderer/Data/Transforms/Aggregate/thrust/DistinctOpEvaluator.h"

#include "QueryRenderer/Data/Transforms/Aggregate/Ops/DistinctOp.h"

namespace QueryRenderer {

DistinctOpEvaluator::DistinctOpEvaluator(const DistinctOp* parent_xform_op)
    : ThrustOpEvaluator<DistinctOpEvaluator>(parent_xform_op) {}

OpType DistinctOpEvaluator::getOpType() const {
  return DistinctOp::operatorType();
}

namespace {
template <typename T>
struct DistinctResultsUnion {
  static std::vector<T> apply(std::vector<AggDataList>& evaluator_results,
                              AnyDataType& curr_val) {
    std::vector<T> tmp_vec1, tmp_vec2;
    std::vector<T>*result_ptr = &tmp_vec1, *prev_result_ptr = &tmp_vec2;

    CHECK(curr_val.isVector());
    auto& curr_result_vec = curr_val.getVectorRef<T>();

    auto curr_elem_itr = evaluator_results.begin();
    if (++curr_elem_itr != evaluator_results.end()) {
      auto const& results = *curr_elem_itr;
      CHECK_EQ(results.size(), 1u);
      auto const val = results[0];
      CHECK(val);
      CHECK(val->isVector());
      CHECK(curr_val.getType() == val->getType())
          << "currval: " << curr_val.getType() << ", val: " << val->getType();
      auto& distinct_result_vec = val->getVectorRef<T>();
      std::set_union(curr_result_vec.begin(),
                     curr_result_vec.end(),
                     distinct_result_vec.begin(),
                     distinct_result_vec.end(),
                     std::back_inserter(*result_ptr));

      while (++curr_elem_itr != evaluator_results.end()) {
        // swap, but handle the original results - doing this to avoid a copy
        std::swap(result_ptr, prev_result_ptr);
        auto const& results = *curr_elem_itr;
        CHECK_EQ(results.size(), 1u);
        auto const val = results[0];
        CHECK(val);
        CHECK(val->isVector());
        CHECK(curr_val.getType() == val->getType())
            << "currval: " << curr_val.getType() << ", val: " << val->getType();
        auto& distinct_result_vec = val->getVectorRef<T>();
        result_ptr->clear();
        std::set_union(prev_result_ptr->begin(),
                       prev_result_ptr->end(),
                       distinct_result_vec.begin(),
                       distinct_result_vec.end(),
                       std::back_inserter(*result_ptr));
      }
    }

    return *result_ptr;
  }
};

}  // namespace

void DistinctOpEvaluator::mergeAndApplyResults(
    std::vector<AggDataList>&& evaluator_results) {
  // NOTE: the input result vector will be destroyed on exit
  auto local_results = std::move(evaluator_results);
  CHECK_GT(local_results.size(), 0u);

  // NOTE: a valid result in op will be checked in op.getResult()
  auto& op_results = local_results[0];
  CHECK_EQ(op_results.size(), 1u);
  CHECK(op_results[0]);
  switch (op_results[0]->getType()) {
    case QueryDataType::INT:
      op_results[0]->set(
          DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::INT>::type>::apply(
              local_results, *(op_results[0])));
      break;
    case QueryDataType::UINT:
      op_results[0]->set(
          DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::UINT>::type>::apply(
              local_results, *(op_results[0])));
      break;
    case QueryDataType::FLOAT:
      op_results[0]->set(
          DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::FLOAT>::type>::apply(
              local_results, *(op_results[0])));
      break;
    case QueryDataType::DOUBLE:
      op_results[0]->set(
          DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::DOUBLE>::type>::apply(
              local_results, *(op_results[0])));
      break;
    case QueryDataType::UINT64:
      op_results[0]->set(
          DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::UINT64>::type>::apply(
              local_results, *(op_results[0])));
      break;
    case QueryDataType::INT64:
      op_results[0]->set(
          DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::INT64>::type>::apply(
              local_results, *(op_results[0])));
      break;
    default:
      CHECK(false) << op_results[0]->getType();
      break;
  }

  takeOwnershipOfResults(std::move(op_results));
}

void DistinctOpEvaluator::validateResults() const {
  ThrustOpEvaluatorUtils::checkSingleValueResults(results_);
  CHECK(results_[0]->isVector());
}

void DistinctOpEvaluator::initWithEmptyData(const QueryDataType data_type) {
  results_ = ThrustOpEvaluatorUtils::createEmptyVectorType(data_type);
}

void DistinctOpEvaluator::initWithNullData(const QueryDataType data_type) {
  initWithEmptyData(data_type);
}

}  // namespace QueryRenderer
