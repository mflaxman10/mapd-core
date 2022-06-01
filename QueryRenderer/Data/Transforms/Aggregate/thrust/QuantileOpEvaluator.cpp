#include "QueryRenderer/Data/Transforms/Aggregate/thrust/QuantileOpEvaluator.h"

#ifdef HAVE_CUDA
#include "GfxInterop/Utils/CudaErrorCheck.h"
#endif  // HAVE_CUDA

#include "CudaMgr/CudaMgr.h"
#include "DataMgr/DataMgr.h"
#include "QueryRenderer/Data/Transforms/Aggregate/Ops/QuantileOp.h"

namespace QueryRenderer {

namespace {
template <typename T>
std::vector<T> getQuantilesFromDistinctHistogram(
    const AnyDataType& distinct_vals,
    const std::vector<uint32_t>& distinct_cnts,
    const uint64_t population_size,
    const QuantileProps& props) {
  if (props.num_quantiles == 1) {
    return {distinct_vals.getValAtIndex<T>(0)};
  }

  std::vector<T> quantiles;
  if (props.include_extrema) {
    quantiles.push_back(distinct_vals.getValAtIndex<T>(0));
  }
  if (population_size == 1) {
    quantiles.resize(quantiles.size() + props.num_quantiles - 1,
                     distinct_vals.getValAtIndex<T>(0));
  } else {
    double curr_idx{0};
    auto population_size_d = static_cast<double>(population_size);
    double quantile_diff =
        (population_size_d - 1) / std::max(static_cast<double>(props.num_quantiles), 1.0);
    double curr_quantile = quantile_diff;
    double quantile_idx = std::floor(curr_quantile);
    bool finished = false;
    for (size_t i = 0; i < distinct_cnts.size() && !finished; ++i) {
      curr_idx += static_cast<double>(distinct_cnts[i]);
      while (quantile_idx < curr_idx) {
        auto value0 = distinct_vals.getValAtIndex<T>(i);
        if (quantile_idx + 1 == curr_idx) {
          auto value1 = distinct_vals.getValAtIndex<T>(i + 1);
          quantiles.push_back(value0 +
                              (value1 - value0) * (curr_quantile - quantile_idx));
        } else {
          quantiles.push_back(value0);
        }

        curr_quantile += quantile_diff;
        if (std::abs(curr_quantile - population_size_d + 1) <= 0.00001) {
          finished = true;
          break;
        }
        quantile_idx = std::floor(curr_quantile);
      }
    }
  }
  if (props.include_extrema) {
    quantiles.push_back(distinct_vals.getValAtIndex<T>(distinct_cnts.size() - 1));
    CHECK_EQ(quantiles.size(), static_cast<size_t>(props.num_quantiles + 1));
  } else {
    CHECK_EQ(quantiles.size(), static_cast<size_t>(props.num_quantiles - 1));
  }
  return quantiles;
}

std::vector<std::shared_ptr<AnyDataType>> buildQuantileResultFromDistinctHistogramResults(
    const std::vector<std::shared_ptr<AnyDataType>>& distinct_result,
    const QuantileProps& props) {
  const std::vector<uint32_t>* cnt_vec;
  if (distinct_result[1]->getType() == QueryDataType::UINT) {
    cnt_vec = &distinct_result[1]->getVectorRef<uint32_t>();
  } else {
    // TODO(croot): we should be assured that all values in the int case (which is
    // created due to sql_types not having an unsigned int version, so can't convert to
    // unsigned int during distributed) are > 0. But should we check? And should we
    // check that they're all < min<int>?
    cnt_vec = reinterpret_cast<const std::vector<uint32_t>*>(
        &distinct_result[1]->getVectorRef<int32_t>());
  }
  uint64_t sum{0};
  for (auto const& item_cnt : *cnt_vec) {
    CHECK_GT(item_cnt, 0u) << item_cnt;
    CHECK_LE(item_cnt, static_cast<uint32_t>(std::numeric_limits<int32_t>::max()))
        << item_cnt;
    sum += item_cnt;
  }

  if (!sum) {
    // TODO(croot): how should we appropriately handle the case where we're trying to
    // calculate the median/quantile on empty data
    return {std::make_shared<AnyDataType>(std::vector<int>())};
  } else {
    switch (distinct_result[0]->getType()) {
      case QueryDataType::INT:
      case QueryDataType::UINT:
      case QueryDataType::FLOAT:
        return {std::make_shared<AnyDataType>(getQuantilesFromDistinctHistogram<float>(
            *distinct_result[0], *cnt_vec, sum, props))};
        break;
      case QueryDataType::INT64:
      case QueryDataType::UINT64:
      case QueryDataType::DOUBLE:
        return {std::make_shared<AnyDataType>(getQuantilesFromDistinctHistogram<double>(
            *distinct_result[0], *cnt_vec, sum, props))};
        break;
      default:
        throw std::runtime_error("Data of type " +
                                 to_string(distinct_result[0]->getType()) +
                                 ". Only single-value types are currently supported "
                                 "for calculating median.");
    }
  }
  CHECK(false);
  return {};
}
}  // namespace

QuantileOpEvaluator::QuantileOpEvaluator(const QuantileOp* parent_xform_op)
    : BaseThrustOpEvaluator(parent_xform_op), props_{} {}
QuantileOpEvaluator::QuantileOpEvaluator(const QuantileOp* parent_xform_op,
                                         const QuantileProps& props)
    : BaseThrustOpEvaluator(parent_xform_op), props_{props} {}

OpType QuantileOpEvaluator::getOpType() const {
  return QuantileOp::operatorType(props_.num_quantiles == 2 && !props_.include_extrema);
}

void QuantileOpEvaluator::initWithEmptyData(const QueryDataType data_type) {
  // this should not be called
  CHECK(false);
}

void QuantileOpEvaluator::initWithNullData(const QueryDataType data_type) {
  initWithEmptyData(data_type);
}

OpEvaluatorShPtr QuantileOpEvaluator::create(
    const QuantileOp* parent_xform_op,
    Data_Namespace::DataMgr& data_mgr,
    const std::unordered_map<std::string, OpEvaluatorShPtr>& dependency_results,
    const std::string& distinct_histogram_attr,
    const QuantileProps& props) {
  std::shared_ptr<QuantileOpEvaluator> eval_op(
      new QuantileOpEvaluator(parent_xform_op, props));

  auto distinct_itr = dependency_results.find(distinct_histogram_attr);
  CHECK(distinct_itr != dependency_results.end());

  // NOTE: not checking that varresult are defined
  // because the getResult() call does that
  auto const& distinct_result = distinct_itr->second->getResults();
  CHECK_EQ(distinct_result.size(), 2u);
  CHECK(distinct_result[0]);
  CHECK(distinct_result[1]);
  CHECK(distinct_result[0]->isVector());
  CHECK(distinct_result[1]->isVector());
  CHECK_EQ(distinct_result[0]->size(), distinct_result[1]->size());
  CHECK(distinct_result[1]->getType() == QueryDataType::UINT ||
        distinct_result[1]->getType() == QueryDataType::INT)
      << distinct_result[1]->getType();

  const size_t min_size_for_thrust =
      50000;  // 50K seems like a good middleground # to determine when to
              // use thrust. On my machine, thrust started winning with about 200K
              // values, but my machine has Intel Xeon E5-1650 w/ 3.5GHz and 6 cores.
              // 50K seemed like a good middle-ground value to handle slower processors.
              // TODO(croot): make this dynamic or system-dependent?
  if (distinct_result[0]->size() > min_size_for_thrust) {
    // NOTE: we're not running this through the evaluateThrustOperatorFromDepResults()
    // call because that evaluator is intended to be run for operators that are
    // merge-able in distributed mode. Quantiles are not merge-able as they require all
    // the merged histogram results up front, so no merging is necessary. That means,
    // when we get to this point, all the data required should be available.

#ifdef HAVE_CUDA
    auto& cuda_ctx_vector = data_mgr.getCudaMgr()->getDeviceContexts();
    // TODO(croot): have a better metric for which gpu to use here
    // Use the one with less gpu memory?
    // Defaulting to the first for now.
    CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cuda_ctx_vector[0]), 0);
#endif  // HAVE_CUDA
    auto thrust_context = DataMgrThrustContext(ThrustAllocator(&data_mgr, 0));
    auto thrust_op_executor = ThrustOpExecutor(thrust_context);
    eval_op->takeOwnershipOfResults(
        thrust_op_executor.executeOp(*eval_op, distinct_result));
  } else {
    eval_op->results_ =
        buildQuantileResultFromDistinctHistogramResults(distinct_result, props);
  }
  return eval_op;
}

}  // namespace QueryRenderer
