#include "QueryRenderer/Data/Transforms/Aggregate/thrust/QueryDataThrustAggregator.h"

#include "CudaMgr/CudaMgr.h"
#include "DataMgr/DataMgr.h"
#include "QueryRenderer/Data/Transforms/Aggregate/AggXformOp.h"
#include "QueryRenderer/Data/Transforms/Utils.h"
#include "QueryRenderer/Utils/RapidJSONUtils.h"
#include "QueryRenderer/Utils/TypeUtils.h"
#include "QueryRenderer/Utils/thrust/ThrustBufferColumn.h"

#ifdef HAVE_CUDA
#include "GfxInterop/Utils/CudaErrorCheck.h"
#endif  // HAVE_CUDA

namespace QueryRenderer {

namespace {
void check_single_value_results(const AggDataList& r) {
  CHECK_EQ(r.size(), 1u);
  CHECK(r[0] != nullptr);
}

void check_single_value_results_for_merge(const AggDataList& r1, const AggDataList& r2) {
  CHECK_EQ(r1.size(), 1u);
  CHECK_EQ(r2.size(), r1.size());
  CHECK(r1[0] != nullptr);
  CHECK(r2[0] != nullptr);
}

template <QueryDataType DataType>
AggDataList create_null_data_from_type() {
  return {std::make_shared<AnyDataType>(
      DataType, getNullValue<typename QueryDataTypeSelector<DataType>::type>())};
}

template <QueryDataType DataType>
static AggDataList create_empty_data_from_type() {
  return {std::make_shared<AnyDataType>(
      DataType, typename QueryDataTypeSelector<DataType>::type(0))};
}
}  // namespace

BaseThrustOpEvaluator::BaseThrustOpEvaluator(const XformOp* parent_xform_op)
    : OpEvaluator(parent_xform_op), execution_context_{nullptr} {}

AggDataList BaseThrustOpEvaluator::createSingularNullFromType(
    const QueryDataType data_type) {
  switch (data_type) {
    case QueryDataType::INT:
      return create_null_data_from_type<QueryDataType::INT>();
      break;
    case QueryDataType::UINT:
      return create_null_data_from_type<QueryDataType::UINT>();
      break;
    case QueryDataType::FLOAT:
      return create_null_data_from_type<QueryDataType::FLOAT>();
      break;
    case QueryDataType::DOUBLE:
      return create_null_data_from_type<QueryDataType::DOUBLE>();
      break;
    case QueryDataType::UINT64:
      return create_null_data_from_type<QueryDataType::UINT64>();
      break;
    case QueryDataType::INT64:
      return create_null_data_from_type<QueryDataType::INT64>();
      break;
    default:
      throw std::runtime_error("Cannot init null data with type " + to_string(data_type));
  }
}

AggDataList BaseThrustOpEvaluator::createSingularValueFromType(
    const QueryDataType data_type) {
  switch (data_type) {
    case QueryDataType::INT:
      return create_empty_data_from_type<QueryDataType::INT>();
      break;
    case QueryDataType::UINT:
      return create_empty_data_from_type<QueryDataType::UINT>();
      break;
    case QueryDataType::FLOAT:
      return create_empty_data_from_type<QueryDataType::FLOAT>();
      break;
    case QueryDataType::DOUBLE:
      return create_empty_data_from_type<QueryDataType::DOUBLE>();
      break;
    case QueryDataType::UINT64:
      return create_empty_data_from_type<QueryDataType::UINT64>();
      break;
    case QueryDataType::INT64:
      return create_empty_data_from_type<QueryDataType::INT64>();
      break;
    default:
      throw std::runtime_error("Cannot init null data with type " + to_string(data_type));
  }
}

ThrustOpEvaluator::ThrustOpEvaluator(const XformOp* parent_xform_op)
    : BaseThrustOpEvaluator(parent_xform_op) {}

void ThrustOpEvaluator::runOp(std::shared_ptr<ThrustOpEvaluator>& op_evaluator,
                              InteropBufferInfo interop_buffer_info,
                              const LayoutAttrInfo& input_info) {
  CHECK(op_evaluator);
  auto const dataType = LayoutAttrInfo::getTypeFromLayoutAttr(input_info);

  auto* layout_buffer = interop_buffer_info.layout_buffer;
  auto offset =
      layout_buffer->getLayoutManager().getOffsetBytes(input_info.buffer_layout);
  interop_buffer_info.mapped_buffer_descriptor.handle += offset;
  interop_buffer_info.mapped_buffer_descriptor.num_bytes =
      layout_buffer->getLayoutManager().getNumUsedBytes(input_info.buffer_layout);

  std::shared_ptr<ThrustBufferColumn<int64_t>> key_col;
  if (input_info.buffer_layout->hasAttribute("key") &&
      input_info.buffer_layout->getAttributeType("key") == gfx::BufferAttrType::kInt64) {
    key_col = createThrustBufferColumn<int64_t>(
        interop_buffer_info.mapped_buffer_descriptor, "key", input_info.buffer_layout);
  }

  try {
    op_evaluator->runOp(interop_buffer_info, input_info, dataType, key_col);
  } catch (std::bad_alloc& err) {
    throw gfx::OutOfGpuMemoryError(err.what());
  } catch (::thrust::system_error& err) {
    throw std::runtime_error(err.what());
  }
}

void ThrustOpEvaluator::runOp(
    const InteropBufferInfo& interop_buffer_info,
    const LayoutAttrInfo& input_info,
    const QueryDataType column_data_type,
    const std::shared_ptr<ThrustBufferColumn<int64_t, 1>>& key_col) {
  CHECK(false) << "Thrust op evaluation for operator " << getOpType() << " on column \""
               << input_info.attr_name << " is not supported.";
}

void ThrustCountOpEvaluator::merge(const OpEvaluator& op) {
  auto const& op_results = op.getResults();
  check_single_value_results_for_merge(results_, op_results);
  *(results_[0]) += *(op_results[0]);
}

void ThrustCountOpEvaluator::validateData(const AggDataList& data) {
  check_single_value_results(data);
  CHECK(!data[0]->isVector());
}

ThrustCountOpEvaluator::ThrustCountOpEvaluator(const XformOp* parent_xform_op)
    : ThrustOpEvaluator(parent_xform_op) {}

void ThrustCountOpEvaluator::initWithNullData(const QueryDataType data_type) {
  initWithEmptyData(data_type);
}

void ThrustCountOpEvaluator::initWithEmptyData(const QueryDataType data_type) {
  results_ = {std::make_shared<AnyDataType>(QueryDataType::UINT, uint32_t(0))};
}

ThrustSumOpEvaluator::ThrustSumOpEvaluator(const XformOp* parent_xform_op)
    : ThrustCountOpEvaluator(parent_xform_op) {}

void ThrustSumOpEvaluator::initWithNullData(const QueryDataType data_type) {
  results_ = createSingularNullFromType(data_type);
}

void ThrustSumOpEvaluator::initWithEmptyData(const QueryDataType data_type) {
  results_ = createSingularValueFromType(data_type);
}

ThrustDepResultOpEvaluator::ThrustDepResultOpEvaluator(const XformOp* parent_xform_op)
    : BaseThrustOpEvaluator(parent_xform_op) {}

void ThrustDepResultOpEvaluator::runOpFromDepResults(const OpEvaluatorShPtr& dep_op) {
  CHECK(dep_op);
  CHECK(false) << "Thrust op evaluation for operator " << getOpType()
               << " with dependency " << dep_op->getOpType() << "is not supported.";
}

/************************ MIN evaluator ************************/
template <>
void AggMinMaxOpEvaluator<AggMinOp>::merge(const OpEvaluator& op) {
  auto const& op_results = op.getResults();
  check_single_value_results_for_merge(results_, op_results);
  *(results_[0]) = std::min(*(results_[0]), *(op_results[0]), AnyDataType::minCompare);
}

template <>
void AggMinMaxOpEvaluator<AggMinOp>::validateData(const AggDataList& data) {
  check_single_value_results(data);
  CHECK(!data[0]->isVector());
}

/************************ MAX evaluator ************************/
template <>
void AggMinMaxOpEvaluator<AggMaxOp>::merge(const OpEvaluator& op) {
  auto const& op_results = op.getResults();
  check_single_value_results_for_merge(results_, op_results);
  *(results_[0]) = std::max(*(results_[0]), *(op_results[0]), AnyDataType::maxCompare);
}

template <>
void AggMinMaxOpEvaluator<AggMaxOp>::validateData(const AggDataList& data) {
  check_single_value_results(data);
  CHECK(!data[0]->isVector());
}

/************************ SUM evaluator ************************/
AggSumEvaluator::AggSumEvaluator(const AggSumOp* parent_xform_op)
    : ThrustSumOpEvaluator(parent_xform_op) {}

OpType AggSumEvaluator::getOpType() const {
  return AggSumOp::operatorType();
}

/********************* SQDIFFSUM evaluator *********************/
AggSqDiffSumEvaluator::AggSqDiffSumEvaluator(const AggSqDiffSumOp* parent_xform_op)
    : ThrustSumOpEvaluator(parent_xform_op) {}

AggSqDiffSumEvaluator::AggSqDiffSumEvaluator(const AggSqDiffSumOp* parent_xform_op,
                                             const OpEvaluatorShPtr& avg_op)
    : ThrustSumOpEvaluator(parent_xform_op) {
  CHECK(avg_op);
  auto const& avg_results = avg_op->getResults();
  CHECK_EQ(avg_results.size(), 1u);
  avg_result_ = avg_results[0];
  CHECK(avg_result_);
}

OpType AggSqDiffSumEvaluator::getOpType() const {
  return AggSqDiffSumOp::operatorType();
}

void AggSqDiffSumEvaluator::initWithNullData(const QueryDataType data_type) {
  results_ = createSingularNullFromType(getFloatEquivalentType(data_type));
}

void AggSqDiffSumEvaluator::initWithEmptyData(const QueryDataType data_type) {
  results_ = createSingularValueFromType(getFloatEquivalentType(data_type));
}

/********************** DISTINCT evaluator *********************/
AggDistinctEvaluator::AggDistinctEvaluator(const AggDistinctOp* parent_xform_op)
    : ThrustOpEvaluator(parent_xform_op) {}

OpType AggDistinctEvaluator::getOpType() const {
  return AggDistinctOp::operatorType();
}

namespace {
template <typename T>
struct DistinctResultsUnion {
  static std::vector<T> apply(std::vector<OpEvaluatorShPtr>& evaluator_data,
                              AnyDataType& curr_val) {
    std::vector<T> tmp_vec1, tmp_vec2;
    std::vector<T>*result_ptr = &tmp_vec1, *prev_result_ptr = &tmp_vec2;

    CHECK(curr_val.isVector());
    auto& curr_result_vec = curr_val.getVectorRef<T>();

    auto curr_elem_itr = evaluator_data.begin();
    if (++curr_elem_itr != evaluator_data.end()) {
      auto op_ptr = curr_elem_itr->get();
      CHECK(op_ptr);
      auto const& results = op_ptr->getResults();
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

      while (++curr_elem_itr != evaluator_data.end()) {
        // swap, but handle the original results - doing this to avoid a copy
        std::swap(result_ptr, prev_result_ptr);
        op_ptr = curr_elem_itr->get();
        CHECK(op_ptr);
        auto const& results = op_ptr->getResults();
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

AggDataList create_empty_vector_type(const QueryDataType data_type) {
  switch (data_type) {
    case QueryDataType::INT:
      return {std::make_shared<AnyDataType>(
          std::vector<QueryDataTypeSelector<QueryDataType::INT>::type>())};
    case QueryDataType::UINT:
      return {std::make_shared<AnyDataType>(
          std::vector<QueryDataTypeSelector<QueryDataType::UINT>::type>())};
    case QueryDataType::FLOAT:
      return {std::make_shared<AnyDataType>(
          std::vector<QueryDataTypeSelector<QueryDataType::FLOAT>::type>())};
    case QueryDataType::DOUBLE:
      return {std::make_shared<AnyDataType>(
          std::vector<QueryDataTypeSelector<QueryDataType::DOUBLE>::type>())};
    case QueryDataType::UINT64:
      return {std::make_shared<AnyDataType>(
          std::vector<QueryDataTypeSelector<QueryDataType::UINT64>::type>())};
    case QueryDataType::INT64:
      return {std::make_shared<AnyDataType>(
          std::vector<QueryDataTypeSelector<QueryDataType::INT64>::type>())};
    default:
      throw std::runtime_error("Cannot init empty vector data with type " +
                               to_string(data_type));
  }
  return {};
}

}  // namespace

OpEvaluatorShPtr AggDistinctEvaluator::mergeEvaluators(
    std::vector<OpEvaluatorShPtr>& evaluator_data) {
  auto elem_itr = evaluator_data.begin();
  auto op_eval = *elem_itr;
  CHECK(op_eval);
  // NOTE: a valid result in op will be checked in op.getResult()
  auto op_results = op_eval->getResults();
  CHECK_EQ(op_results.size(), 1u);
  CHECK(op_results[0]);
  switch (op_results[0]->getType()) {
    case QueryDataType::INT:
      op_results[0]->set(
          DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::INT>::type>::apply(
              evaluator_data, *(op_results[0])));
      break;
    case QueryDataType::UINT:
      op_results[0]->set(
          DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::UINT>::type>::apply(
              evaluator_data, *(op_results[0])));
      break;
    case QueryDataType::FLOAT:
      op_results[0]->set(
          DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::FLOAT>::type>::apply(
              evaluator_data, *(op_results[0])));
      break;
    case QueryDataType::DOUBLE:
      op_results[0]->set(
          DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::DOUBLE>::type>::apply(
              evaluator_data, *(op_results[0])));
      break;
    case QueryDataType::UINT64:
      op_results[0]->set(
          DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::UINT64>::type>::apply(
              evaluator_data, *(op_results[0])));
      break;
    case QueryDataType::INT64:
      op_results[0]->set(
          DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::INT64>::type>::apply(
              evaluator_data, *(op_results[0])));
      break;
    default:
      CHECK(false) << op_results[0]->getType();
      break;
  }
  return op_eval;
}

void AggDistinctEvaluator::validateData(const AggDataList& data) {
  check_single_value_results(data);
  CHECK(data[0]->isVector());
}

void AggDistinctEvaluator::initWithEmptyData(const QueryDataType data_type) {
  results_ = create_empty_vector_type(data_type);
}

void AggDistinctEvaluator::initWithNullData(const QueryDataType data_type) {
  initWithEmptyData(data_type);
}

/*************** DISTINCT_HISTOGRAM evaluation *****************/
decltype(AggDistinctHistogramProps::approximate)
AggDistinctHistogramProps::getApproximateFromJSONObj(const JSONLocation& json_loc) {
  CHECK(json_loc.isObject());

  std::remove_const<decltype(num_bins)>::type json_approx = defaultApproximate();
  auto const approx_loc = json_loc.getMember(JSONSchema_v1::Xform::kApproximateProp);
  if (approx_loc.isValid()) {
    RUNTIME_EX_ASSERT(approx_loc.isBool(),
                      RapidJSONUtils::createJsonParseError(
                          approx_loc,
                          "The \"" + std::string(JSONSchema_v1::Xform::kApproximateProp) +
                              "\" property of the aggregator operator " +
                              RapidJSONUtils::getObjAsString(json_loc.getValueRef()) +
                              " must be a boolean."));
    json_approx = approx_loc.getBool();
  }

  return json_approx;
}

decltype(AggDistinctHistogramProps::num_bins)
AggDistinctHistogramProps::getNumBinsFromJSONObj(const JSONLocation& json_loc) {
  CHECK(json_loc.isObject());

  std::remove_const<decltype(num_bins)>::type json_num_bins = defaultNumBins();
  auto const num_bins_loc = json_loc.getMember(JSONSchema_v1::Xform::kNumBinsProp);
  if (num_bins_loc.isValid()) {
    RUNTIME_EX_ASSERT(num_bins_loc.isUint(),
                      RapidJSONUtils::createJsonParseError(
                          num_bins_loc,
                          "The \"" + std::string(JSONSchema_v1::Xform::kNumBinsProp) +
                              "\" aggregator property must be an integer."));

    json_num_bins = num_bins_loc.getUint();
    RUNTIME_EX_ASSERT(json_num_bins >= 1 && json_num_bins <= 10000,
                      RapidJSONUtils::createJsonParseError(
                          num_bins_loc,
                          "The \"" + std::string(JSONSchema_v1::Xform::kNumBinsProp) +
                              "\" aggregator property must be between 1 and 10000."));
  }

  return json_num_bins;
}

AggDistinctHistogramProps::AggDistinctHistogramProps(const bool in_approximate,
                                                     const size_t in_num_bins)
    : approximate(in_approximate), num_bins(in_num_bins) {
  validate();
}

AggDistinctHistogramProps::AggDistinctHistogramProps(const JSONLocation& json_loc)
    : AggDistinctHistogramProps(getApproximateFromJSONObj(json_loc),
                                getNumBinsFromJSONObj(json_loc)) {}

void AggDistinctHistogramProps::validate() {
  if (num_bins == 0 || num_bins > 10000) {
    throw std::runtime_error("num bins must be in the range 1-10000");
  }
}

AggDistinctHistogramProps::AggDistinctHistogramProps(
    const std::vector<AnyDataType>& deserialized_props)
    : AggDistinctHistogramProps() {
  CHECK_EQ(deserialized_props.size(), 2u);
  CHECK(deserialized_props[0].getType() == QueryDataType::BOOL);
  CHECK(deserialized_props[1].getType() == QueryDataType::UINT);
  const_cast<bool&>(approximate) = deserialized_props[0].getVal<bool>();
  const_cast<size_t&>(num_bins) = deserialized_props[1].getVal<size_t>();
}

void AggDistinctHistogramProps::serialize(std::stringstream& ss) const {
  ss << " " << approximate << " " << num_bins;
}

std::vector<AnyDataType> AggDistinctHistogramProps::deserialize(std::istringstream& ss) {
  std::remove_const<decltype(approximate)>::type approximate;
  std::remove_const<decltype(num_bins)>::type num_bins;
  ss >> approximate;
  ss >> num_bins;
  return {AnyDataType(QueryDataType::BOOL, approximate),
          AnyDataType(QueryDataType::UINT, static_cast<unsigned int>(num_bins))};
}

AggDistinctHistogramEvaluator::AggDistinctHistogramEvaluator(
    const AggDistinctHistogramOp* parent_xform_op)
    : ThrustOpEvaluator(parent_xform_op), props_{} {}

AggDistinctHistogramEvaluator::AggDistinctHistogramEvaluator(
    const AggDistinctHistogramOp* parent_xform_op,
    const AggDistinctHistogramProps& props)
    : ThrustOpEvaluator(parent_xform_op), props_{props} {}

AggDistinctHistogramEvaluator::AggDistinctHistogramEvaluator(
    const AggDistinctHistogramOp* parent_xform_op,
    const std::vector<AnyDataType>& deserialized_props)
    : ThrustOpEvaluator(parent_xform_op), props_{deserialized_props} {}

OpType AggDistinctHistogramEvaluator::getOpType() const {
  return AggDistinctHistogramOp::operatorType();
}

namespace {
template <typename T>
struct DistinctHistogramResultsUnion {
  static void distinct_set_union(
      const std::vector<T>& values1,
      const std::vector<uint32_t>& cnts1,
      const std::vector<T>& values2,
      const std::vector<uint32_t>& cnts2,
      std::back_insert_iterator<std::vector<T>> values_first,
      std::back_insert_iterator<std::vector<uint32_t>> cnts_first) {
    auto const cnt_max = static_cast<uint32_t>(std::numeric_limits<int32_t>::max());
    CHECK_EQ(values1.size(), cnts1.size());
    CHECK_EQ(values2.size(), cnts2.size());
    auto first_vals1 = values1.begin();
    auto last_vals1 = values1.end();
    auto first_cnts1 = cnts1.begin();
    auto last_cnts1 = cnts1.end();
    auto first_vals2 = values2.begin();
    auto last_vals2 = values2.end();
    auto first_cnts2 = cnts2.begin();
    auto last_cnts2 = cnts2.end();
    for (; first_vals1 != last_vals1; ++values_first, ++cnts_first) {
      if (first_vals2 == last_vals2) {
        std::copy(first_vals1, last_vals1, values_first);
        if (first_cnts1 != last_cnts1) {
          CHECK_GE(*first_cnts1, 0u) << *first_cnts1;
          CHECK_LE(*first_cnts1, cnt_max) << *first_cnts1;
          CHECK_GE(*(last_cnts1 - 1), 0u) << *(last_cnts1 - 1);
          CHECK_LE(*(last_cnts1 - 1), cnt_max) << *(last_cnts1 - 1);
        }
        std::copy(first_cnts1, last_cnts1, cnts_first);
        return;
      }
      if (*first_vals2 == *first_vals1) {
        *values_first = *first_vals2++;
        CHECK_GE(*first_cnts1, 0u) << *first_cnts1;
        CHECK_LE(*first_cnts1, cnt_max) << *first_cnts1;
        CHECK_GE(*first_cnts2, 0u) << *first_cnts2;
        CHECK_LE(*first_cnts2, cnt_max) << *first_cnts2;
        *cnts_first = *first_cnts1++ + *first_cnts2++;
        ++first_vals1;
      } else if (*first_vals2 < *first_vals1) {
        CHECK_GE(*first_cnts2, 0u) << *first_cnts2;
        CHECK_LE(*first_cnts2, cnt_max) << *first_cnts2;
        *values_first = *first_vals2++;
        *cnts_first = *first_cnts2++;
      } else {
        CHECK_GE(*first_cnts1, 0u) << *first_cnts1;
        CHECK_LE(*first_cnts1, cnt_max) << *first_cnts1;
        *values_first = *first_vals1++;
        *cnts_first = *first_cnts1++;
      }
    }
    std::copy(first_vals2, last_vals2, values_first);
    if (first_cnts2 != last_cnts2) {
      CHECK_GE(*first_cnts2, 0u) << *first_cnts2;
      CHECK_LE(*first_cnts2, cnt_max) << *first_cnts2;
      CHECK_GE(*(last_cnts2 - 1), 0u) << *(last_cnts2 - 1);
      CHECK_LE(*(last_cnts2 - 1), cnt_max) << *(last_cnts2 - 1);
    }
    std::copy(first_cnts2, last_cnts2, cnts_first);
  }

  static std::pair<std::vector<T>, std::vector<uint32_t>> apply_union(
      std::vector<OpEvaluatorShPtr>& evaluator_data,
      AnyDataType& curr_val,
      AnyDataType& curr_cnt) {
    std::vector<T> tmp_vec1, tmp_vec2;
    std::vector<uint32_t> tmp_cnt1, tmp_cnt2;
    std::vector<T>*result_ptr = &tmp_vec1, *prev_result_ptr = &tmp_vec2;
    std::vector<uint32_t>*result_cnt_ptr = &tmp_cnt1, *prev_result_cnt_ptr = &tmp_cnt2;

    CHECK(curr_val.isVector());
    CHECK(curr_cnt.isVector());
    CHECK_EQ(curr_val.size(), curr_cnt.size());
    auto& curr_result_vec = curr_val.getVectorRef<T>();

    const bool is_cnt_unsigned = curr_cnt.getType() == QueryDataType::UINT;
    auto curr_result_cnt_vec =
        (is_cnt_unsigned ? &curr_cnt.getVectorRef<uint32_t>()
                         : reinterpret_cast<const std::vector<uint32_t>*>(
                               &curr_cnt.getVectorRef<int32_t>()));

    // TODO(croot): find a faster merge routine, either multi-threaded
    // or using GPU (via thrust presumably)

    auto curr_elem_itr = evaluator_data.begin();
    if (++curr_elem_itr != evaluator_data.end()) {
      auto op_ptr = *curr_elem_itr;
      CHECK(op_ptr);
      auto const& results = op_ptr->getResults();
      CHECK_EQ(results.size(), 2u);
      auto const val = results[0];
      auto const cnt = results[1];
      CHECK(val);
      CHECK(val->isVector());
      CHECK(cnt);
      CHECK(cnt->isVector());
      CHECK_EQ(val->size(), cnt->size());
      CHECK(curr_val.getType() == val->getType())
          << "curr_val: " << curr_val.getType() << ", val: " << val->getType();
      CHECK(curr_cnt.getType() == cnt->getType())
          << "curr_cnt: " << curr_cnt.getType() << ", cnt: " << cnt->getType();
      auto& distinct_result_vec = val->getVectorRef<T>();
      auto distinct_result_cnt_vec =
          (is_cnt_unsigned ? &cnt->getVectorRef<uint32_t>()
                           : reinterpret_cast<const std::vector<uint32_t>*>(
                                 &cnt->getVectorRef<int32_t>()));
      distinct_set_union(curr_result_vec,
                         *curr_result_cnt_vec,
                         distinct_result_vec,
                         *distinct_result_cnt_vec,
                         std::back_inserter(*result_ptr),
                         std::back_inserter(*result_cnt_ptr));

      while (++curr_elem_itr != evaluator_data.end()) {
        // swap, but handle the original results - doing this to avoid a copy
        std::swap(result_ptr, prev_result_ptr);
        std::swap(result_cnt_ptr, prev_result_cnt_ptr);
        op_ptr = *curr_elem_itr;
        CHECK(op_ptr);
        auto const& results = op_ptr->getResults();
        CHECK_EQ(results.size(), 2u);
        auto const val = results[0];
        auto const cnt = results[1];
        CHECK(val);
        CHECK(val->isVector());
        CHECK(cnt);
        CHECK(cnt->isVector());
        CHECK_EQ(val->size(), cnt->size());
        CHECK(curr_val.getType() == val->getType())
            << "curr_val: " << curr_val.getType() << ", val: " << val->getType();
        CHECK(curr_cnt.getType() == cnt->getType())
            << "curr_cnt: " << curr_cnt.getType() << ", cnt: " << cnt->getType();
        auto& distinct_result_vec = val->getVectorRef<T>();
        auto distinct_result_cnt_vec =
            (is_cnt_unsigned ? &cnt->getVectorRef<uint32_t>()
                             : reinterpret_cast<const std::vector<uint32_t>*>(
                                   &cnt->getVectorRef<int32_t>()));
        result_ptr->clear();
        result_cnt_ptr->clear();
        distinct_set_union(*prev_result_ptr,
                           *prev_result_cnt_ptr,
                           distinct_result_vec,
                           *distinct_result_cnt_vec,
                           std::back_inserter(*result_ptr),
                           std::back_inserter(*result_cnt_ptr));
      }
    }

    return std::make_pair(*result_ptr, *result_cnt_ptr);
  }
};
}  // namespace

OpEvaluatorShPtr AggDistinctHistogramEvaluator::mergeEvaluators(
    std::vector<OpEvaluatorShPtr>& evaluator_data) {
  auto elem_itr = evaluator_data.begin();
  auto op_eval = *elem_itr;
  CHECK(op_eval);
  // NOTE: a valid result in op will be checked in op.getResult()
  auto op_results = op_eval->getResults();
  CHECK_EQ(op_results.size(), 2u);
  CHECK(op_results[0]);
  CHECK(op_results[1]);
  CHECK(op_results[1]->getType() == QueryDataType::UINT ||
        op_results[1]->getType() == QueryDataType::INT);
  switch (op_results[0]->getType()) {
    case QueryDataType::INT: {
      auto const result = DistinctHistogramResultsUnion<
          QueryDataTypeSelector<QueryDataType::INT>::type>::apply_union(evaluator_data,
                                                                        *op_results[0],
                                                                        *op_results[1]);
      op_results[0]->set(std::move(result.first));
      op_results[1]->set(std::move(result.second));
      break;
    }
    case QueryDataType::UINT: {
      auto const result = DistinctHistogramResultsUnion<
          QueryDataTypeSelector<QueryDataType::UINT>::type>::apply_union(evaluator_data,
                                                                         *op_results[0],
                                                                         *op_results[1]);
      op_results[0]->set(std::move(result.first));
      op_results[1]->set(std::move(result.second));
      break;
    }
    case QueryDataType::FLOAT: {
      auto const result = DistinctHistogramResultsUnion<
          QueryDataTypeSelector<QueryDataType::FLOAT>::type>::apply_union(evaluator_data,
                                                                          *op_results[0],
                                                                          *op_results[1]);
      op_results[0]->set(std::move(result.first));
      op_results[1]->set(std::move(result.second));
      break;
    }
    case QueryDataType::DOUBLE: {
      auto const result = DistinctHistogramResultsUnion<QueryDataTypeSelector<
          QueryDataType::DOUBLE>::type>::apply_union(evaluator_data,
                                                     *op_results[0],
                                                     *op_results[1]);
      op_results[0]->set(std::move(result.first));
      op_results[1]->set(std::move(result.second));
      break;
    }
    case QueryDataType::UINT64: {
      auto const result = DistinctHistogramResultsUnion<QueryDataTypeSelector<
          QueryDataType::UINT64>::type>::apply_union(evaluator_data,
                                                     *op_results[0],
                                                     *op_results[1]);
      op_results[0]->set(std::move(result.first));
      op_results[1]->set(std::move(result.second));
      break;
    }
    case QueryDataType::INT64: {
      auto const result = DistinctHistogramResultsUnion<
          QueryDataTypeSelector<QueryDataType::INT64>::type>::apply_union(evaluator_data,
                                                                          *op_results[0],
                                                                          *op_results[1]);
      op_results[0]->set(std::move(result.first));
      op_results[1]->set(std::move(result.second));
      break;
    }
    default:
      CHECK(false) << op_results[0]->getType();
      break;
  }
  return op_eval;
}

void AggDistinctHistogramEvaluator::validateData(const AggDataList& data) {
  CHECK_EQ(data.size(), 2u);
  CHECK(data[0] != nullptr);
  CHECK(data[1] != nullptr);
  CHECK(data[0]->isVector());
  CHECK(data[1]->isVector());
  CHECK(data[1]->getType() == QueryDataType::UINT ||
        data[1]->getType() == QueryDataType::INT)
      << data[1]->getType();
}

void AggDistinctHistogramEvaluator::initWithEmptyData(const QueryDataType data_type) {
  results_ = create_empty_vector_type(data_type);
  results_.push_back(std::make_shared<AnyDataType>(std::vector<uint32_t>()));
}

void AggDistinctHistogramEvaluator::initWithNullData(const QueryDataType data_type) {
  initWithEmptyData(data_type);
}

/******************** QUANTILE evaluation **********************/
namespace {
template <typename T>
std::vector<T> getQuantilesFromDistinctHistogram(
    const AnyDataType& distinct_vals,
    const std::vector<uint32_t>& distinct_cnts,
    const uint64_t population_size,
    const AggQuantileProps& props) {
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
    const AggQuantileProps& props) {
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

AggQuantileEvaluator::AggQuantileEvaluator(const AggQuantileOp* parent_xform_op)
    : ThrustDepResultOpEvaluator(parent_xform_op), props_{} {}
AggQuantileEvaluator::AggQuantileEvaluator(const AggQuantileOp* parent_xform_op,
                                           const AggQuantileProps& props)
    : ThrustDepResultOpEvaluator(parent_xform_op), props_{props} {}

OpType AggQuantileEvaluator::getOpType() const {
  return AggQuantileOp::operatorType(props_.num_quantiles == 2 &&
                                     !props_.include_extrema);
}

void AggQuantileEvaluator::initWithEmptyData(const QueryDataType data_type) {
  // this should not be called
  CHECK(false);
}

void AggQuantileEvaluator::initWithNullData(const QueryDataType data_type) {
  initWithEmptyData(data_type);
}

OpEvaluatorShPtr AggQuantileEvaluator::create(
    const AggQuantileOp* parent_xform_op,
    Data_Namespace::DataMgr& data_mgr,
    const std::unordered_map<std::string, OpEvaluatorShPtr>& dependency_results,
    const std::string& distinct_histogram_attr,
    const AggQuantileProps& props) {
  std::shared_ptr<AggQuantileEvaluator> eval_op(
      new AggQuantileEvaluator(parent_xform_op, props));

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
    eval_op->setExecutionContext(
        std::make_unique<DataMgrThrustContext>(ThrustAllocator(&data_mgr, 0)));
    eval_op->runOpFromHistogramResults(distinct_result);
  } else {
    eval_op->results_ =
        buildQuantileResultFromDistinctHistogramResults(distinct_result, props);
  }
  return eval_op;
}

AggQuantileProps::AggQuantileProps(const uint16_t in_num_quantiles,
                                   const bool in_include_extrema,
                                   const bool in_approximate,
                                   const size_t in_num_bins)
    : AggDistinctHistogramOp::Props(in_approximate, in_num_bins)
    , num_quantiles{in_num_quantiles}
    , include_extrema{in_include_extrema} {
  validate();
}

AggQuantileProps::AggQuantileProps(const JSONLocation& json_loc)
    : AggDistinctHistogramOp::Props(json_loc)
    , num_quantiles{getNumQuantilesFromJSONObj(json_loc)}
    , include_extrema{getIncludeExtremaFromJSONObj(json_loc)} {
  validate();
}

void AggQuantileProps::validate() {
  if (num_quantiles == 0 || num_quantiles > 1000) {
    throw std::runtime_error("num quantiles must be in the range 1-1000");
  }
}

decltype(AggQuantileProps::num_quantiles) AggQuantileProps::getNumQuantilesFromJSONObj(
    const JSONLocation& json_loc) {
  CHECK(json_loc.isObject());

  auto const op_type_loc = json_loc.getMember(JSONSchema_v1::Xform::kTypeProp);
  CHECK(op_type_loc.isValid()) << RapidJSONUtils::getPointerPath(json_loc.getPathRef());
  CHECK(op_type_loc.isString());
  auto const which_op =
      static_cast<OpType>(convert_string_to_op_type_enum(op_type_loc.getString()));
  CHECK(which_op == OpType::kQuantile || which_op == OpType::kMedian) << which_op;

  unsigned int num_quantiles{2};
  auto const num_quant_loc = json_loc.getMember(JSONSchema_v1::Xform::kNumQuantilesProp);
  if (which_op == OpType::kMedian) {
    RUNTIME_EX_ASSERT(
        !num_quant_loc.isValid(),
        RapidJSONUtils::createJsonParseError(
            num_quant_loc,
            "The median aggregator operator " +
                RapidJSONUtils::getObjAsString(json_loc.getValueRef()) +
                " must not contain a \"" +
                std::string(JSONSchema_v1::Xform::kNumQuantilesProp) +
                "\" property. That is reserved for quantile operators. The number of "
                "quantiles for a median is always 2, so there's no need to declare \"" +
                std::string(JSONSchema_v1::Xform::kNumQuantilesProp) + "\"."));
  } else {
    RUNTIME_EX_ASSERT(
        num_quant_loc.isValid() && num_quant_loc.isUint() &&
            (num_quantiles = num_quant_loc.getUint()) >= 1 && num_quantiles <= 1000,
        RapidJSONUtils::createJsonParseError(
            num_quant_loc,
            "The quantile aggregator operator " +
                RapidJSONUtils::getObjAsString(json_loc.getValueRef()) +
                " must contain a \"" +
                std::string(JSONSchema_v1::Xform::kNumQuantilesProp) +
                "\" property and it must be an integer between 1 and 1000."));
  }

  return static_cast<uint16_t>(num_quantiles);
}

decltype(AggQuantileProps::include_extrema)
AggQuantileProps::getIncludeExtremaFromJSONObj(const JSONLocation& json_loc) {
  CHECK(json_loc.isObject());

  auto const optype_loc = json_loc.getMember(JSONSchema_v1::Xform::kTypeProp);
  CHECK(optype_loc.isValid()) << RapidJSONUtils::getPointerPath(json_loc.getPathRef());
  CHECK(optype_loc.isString()) << RapidJSONUtils::getPointerPath(optype_loc.getPathRef());
  auto const which_op =
      static_cast<OpType>(convert_string_to_op_type_enum(optype_loc.getString()));
  CHECK(which_op == OpType::kQuantile || which_op == OpType::kMedian) << which_op;

  bool include_extrema = defaultIncludeExtrema();
  auto const inc_extrema_loc =
      json_loc.getMember(JSONSchema_v1::Xform::kIncludeExtremaProp);
  if (inc_extrema_loc.isValid()) {
    RUNTIME_EX_ASSERT(
        which_op != OpType::kMedian,
        RapidJSONUtils::createJsonParseError(
            inc_extrema_loc,
            "The \"" + std::string(JSONSchema_v1::Xform::kIncludeExtremaProp) +
                "\" property for the median aggregator operator is "
                "reserverd for quantile operators. For median operators, the extrema "
                "is "
                "not calculated."));

    RUNTIME_EX_ASSERT(
        inc_extrema_loc.isBool(),
        RapidJSONUtils::createJsonParseError(
            inc_extrema_loc,
            "The \"" + std::string(JSONSchema_v1::Xform::kIncludeExtremaProp) +
                "\" property for the quantile aggregator operator " +
                RapidJSONUtils::getObjAsString(json_loc.getValueRef()) +
                " must be a boolean."));
    include_extrema = inc_extrema_loc.getBool();
  }
  return include_extrema;
}

void AggQuantileProps::serialize(std::stringstream& ss) const {
  AggDistinctHistogramOp::Props::serialize(ss);
  ss << " " << num_quantiles << " " << include_extrema;
}

std::vector<AnyDataType> AggQuantileProps::deserialize(std::istringstream& ss) {
  AggDistinctHistogramOp::Props::deserialize(ss);
  decltype(num_quantiles) num_quantiles;
  decltype(include_extrema) include_extrema;
  ss >> num_quantiles;
  ss >> include_extrema;
  return {AnyDataType(QueryDataType::UINT, static_cast<unsigned int>(num_quantiles)),
          AnyDataType(QueryDataType::BOOL, include_extrema)};
}

/****************** TOPK/BOTTOMK evaluation ********************/
AggTopBottomKEvaluator::AggTopBottomKEvaluator(const AggTopBottomKOp* parent_xform_op)
    : ThrustDepResultOpEvaluator(parent_xform_op), asc_{false}, k_{0} {}
AggTopBottomKEvaluator::AggTopBottomKEvaluator(const AggTopBottomKOp* parent_xform_op,
                                               const bool ascending,
                                               const uint16_t k)
    : ThrustDepResultOpEvaluator(parent_xform_op), asc_{ascending}, k_{k} {}

OpType AggTopBottomKEvaluator::getOpType() const {
  return AggTopBottomKOp::operatorType(asc_);
}

OpEvaluatorShPtr AggTopBottomKEvaluator::mergeEvaluators(
    std::vector<OpEvaluatorShPtr>& evaluator_data) {
  THROW_RUNTIME_EX("TopK/BottomK merging is to be implemented.");
  return nullptr;
}

void AggTopBottomKEvaluator::validateData(const AggDataList& data) {
  check_single_value_results(data);
  CHECK(data[0]->isVector());
}

void AggTopBottomKEvaluator::initWithEmptyData(const QueryDataType data_type) {
  results_ = create_empty_vector_type(data_type);
}

void AggTopBottomKEvaluator::initWithNullData(const QueryDataType data_type) {
  initWithEmptyData(data_type);
}

}  // namespace QueryRenderer
