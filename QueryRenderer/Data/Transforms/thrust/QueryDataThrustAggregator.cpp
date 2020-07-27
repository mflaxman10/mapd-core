#include "QueryDataThrustAggregator.h"

#include <CudaMgr/CudaMgr.h>
#include "../../../Utils/RapidJSONUtils.h"
#include "../../../Utils/TypeUtils.h"
#include "../AggXformOp.h"
#include "../Utils.h"
#include "DataMgr/DataMgr.h"

namespace QueryRenderer {
namespace thrust {

namespace {
void checkSingleValueResults(const AggDataList& r) {
  CHECK_EQ(r.size(), 1u);
  CHECK(r[0] != nullptr);
}

void checkSingleValueResultsForMerge(const AggDataList& r1, const AggDataList& r2) {
  CHECK_EQ(r1.size(), 1u);
  CHECK_EQ(r2.size(), r1.size());
  CHECK(r1[0] != nullptr);
  CHECK(r2[0] != nullptr);
}

template <QueryDataType DataType>
AggDataList createNullDataFromType() {
  return {std::make_shared<AnyDataType>(
      DataType, getNullValue<typename QueryDataTypeSelector<DataType>::type>())};
}

template <QueryDataType DataType>
static AggDataList createEmptyDataFromType() {
  return {std::make_shared<AnyDataType>(
      DataType, typename QueryDataTypeSelector<DataType>::type(0))};
}
}  // namespace

BaseThrustOpEvaluator::BaseThrustOpEvaluator(const XformOp* prnt_xform_op)
    : OpEvaluator(prnt_xform_op), execution_context_(nullptr) {}

AggDataList BaseThrustOpEvaluator::createSingularNullFromType(
    const QueryDataType dataType) {
  switch (dataType) {
    case QueryDataType::INT:
      return createNullDataFromType<QueryDataType::INT>();
      break;
    case QueryDataType::UINT:
      return createNullDataFromType<QueryDataType::UINT>();
      break;
    case QueryDataType::FLOAT:
      return createNullDataFromType<QueryDataType::FLOAT>();
      break;
    case QueryDataType::DOUBLE:
      return createNullDataFromType<QueryDataType::DOUBLE>();
      break;
    case QueryDataType::UINT64:
      return createNullDataFromType<QueryDataType::UINT64>();
      break;
    case QueryDataType::INT64:
      return createNullDataFromType<QueryDataType::INT64>();
      break;
    default:
      throw std::runtime_error("Cannot init null data with type " + to_string(dataType));
  }
}

AggDataList BaseThrustOpEvaluator::createSingularValueFromType(
    const QueryDataType dataType) {
  switch (dataType) {
    case QueryDataType::INT:
      return createEmptyDataFromType<QueryDataType::INT>();
      break;
    case QueryDataType::UINT:
      return createEmptyDataFromType<QueryDataType::UINT>();
      break;
    case QueryDataType::FLOAT:
      return createEmptyDataFromType<QueryDataType::FLOAT>();
      break;
    case QueryDataType::DOUBLE:
      return createEmptyDataFromType<QueryDataType::DOUBLE>();
      break;
    case QueryDataType::UINT64:
      return createEmptyDataFromType<QueryDataType::UINT64>();
      break;
    case QueryDataType::INT64:
      return createEmptyDataFromType<QueryDataType::INT64>();
      break;
    default:
      throw std::runtime_error("Cannot init null data with type " + to_string(dataType));
  }
}

ThrustOpEvaluator::ThrustOpEvaluator(const XformOp* prnt_xform_op,
                                     const int64_t invalid_key)
    : BaseThrustOpEvaluator(prnt_xform_op), invalid_key_(invalid_key) {}

void ThrustOpEvaluator::runOp(
    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
    const size_t numbytes,
    const ThrustInteropBufferMgr::LayoutAttrInfo& inputinfo,
    const QueryDataType columnDataType,
    const ::GfxDriver::LayoutBuffer* buf,
    const std::shared_ptr<ThrustVboColumn<int64_t, 1>>& keyCol) {
#ifdef HAVE_CUDA
  CHECK(false) << "Thrust op evaluation for operator " << getOpType() << " on column \""
               << inputinfo.attr_name << " is not supported.";
#else
  THROW_RUNTIME_EX("Op " + to_string(getOpType()) +
                   " is not implemented yet without CUDA.");
#endif  // HAVE_CUDA
}

void ThrustCountOpEvaluator::merge(const OpEvaluator& op) {
  const auto& op_results = op.getResults();
  checkSingleValueResultsForMerge(results_, op_results);
  *(results_[0]) += *(op_results[0]);
}

void ThrustCountOpEvaluator::validateData(const AggDataList& data) {
  checkSingleValueResults(data);
  CHECK(!data[0]->isVector());
}

ThrustCountOpEvaluator::ThrustCountOpEvaluator(const XformOp* prnt_xform_op,
                                               const int64_t invalid_key)
    : ThrustOpEvaluator(prnt_xform_op, invalid_key) {}

void ThrustCountOpEvaluator::initWithNullData(const QueryDataType dataType) {
  initWithEmptyData(dataType);
}

void ThrustCountOpEvaluator::initWithEmptyData(const QueryDataType dataType) {
  results_ = {std::make_shared<AnyDataType>(QueryDataType::UINT, uint32_t(0))};
}

ThrustSumOpEvaluator::ThrustSumOpEvaluator(const XformOp* prnt_xform_op,
                                           const int64_t invalid_key)
    : ThrustCountOpEvaluator(prnt_xform_op, invalid_key) {}

void ThrustSumOpEvaluator::initWithNullData(const QueryDataType dataType) {
  results_ = createSingularNullFromType(dataType);
}

void ThrustSumOpEvaluator::initWithEmptyData(const QueryDataType dataType) {
  results_ = createSingularValueFromType(dataType);
}

ThrustDepResultOpEvaluator::ThrustDepResultOpEvaluator(const XformOp* prnt_xform_op)
    : BaseThrustOpEvaluator(prnt_xform_op) {}

void ThrustDepResultOpEvaluator::runOpFromDepResults(const OpEvaluatorShPtr& dep_op) {
#ifdef HAVE_CUDA
  CHECK(dep_op);
  CHECK(false) << "Thrust op evaluation for operator " << getOpType()
               << " with dependency " << dep_op->getOpType() << "is not supported.";
#else
  THROW_RUNTIME_EX("Op " + to_string(getOpType()) +
                   " is not implemented yet without CUDA.");
#endif  // HAVE_CUDA
}

/************************ MIN evaluator ************************/
template <>
void AggMinMaxOpEvaluator<AggMinOp>::merge(const OpEvaluator& op) {
  const auto& op_results = op.getResults();
  checkSingleValueResultsForMerge(results_, op_results);
  *(results_[0]) = std::min(*(results_[0]), *(op_results[0]), AnyDataType::minCompare);
}

template <>
void AggMinMaxOpEvaluator<AggMinOp>::validateData(const AggDataList& data) {
  checkSingleValueResults(data);
  CHECK(!data[0]->isVector());
}

/************************ MAX evaluator ************************/
template <>
void AggMinMaxOpEvaluator<AggMaxOp>::merge(const OpEvaluator& op) {
  const auto& op_results = op.getResults();
  checkSingleValueResultsForMerge(results_, op_results);
  *(results_[0]) = std::max(*(results_[0]), *(op_results[0]), AnyDataType::maxCompare);
}

template <>
void AggMinMaxOpEvaluator<AggMaxOp>::validateData(const AggDataList& data) {
  checkSingleValueResults(data);
  CHECK(!data[0]->isVector());
}

/************************ SUM evaluator ************************/
AggSumEvaluator::AggSumEvaluator(const AggSumOp* prnt_xform_op)
    : ThrustSumOpEvaluator(prnt_xform_op, 0) {}
AggSumEvaluator::AggSumEvaluator(const AggSumOp* prnt_xform_op, const int64_t invalid_key)
    : ThrustSumOpEvaluator(prnt_xform_op, invalid_key) {}

OpType AggSumEvaluator::getOpType() const {
  return AggSumOp::operatorType();
}

/********************* SQDIFFSUM evaluator *********************/
AggSqDiffSumEvaluator::AggSqDiffSumEvaluator(const AggSqDiffSumOp* prnt_xform_op)
    : ThrustSumOpEvaluator(prnt_xform_op, 0) {}
AggSqDiffSumEvaluator::AggSqDiffSumEvaluator(const AggSqDiffSumOp* prnt_xform_op,
                                             const int64_t invalid_key)
    : ThrustSumOpEvaluator(prnt_xform_op, invalid_key) {}

AggSqDiffSumEvaluator::AggSqDiffSumEvaluator(const AggSqDiffSumOp* prnt_xform_op,
                                             const int64_t invalid_key,
                                             const OpEvaluatorShPtr& avgOp)
    : ThrustSumOpEvaluator(prnt_xform_op, invalid_key) {
  CHECK(avgOp);
  const auto& avgResults = avgOp->getResults();
  CHECK_EQ(avgResults.size(), 1u);
  avg_result_ = avgResults[0];
  CHECK(avg_result_);
}

OpType AggSqDiffSumEvaluator::getOpType() const {
  return AggSqDiffSumOp::operatorType();
}

void AggSqDiffSumEvaluator::initWithNullData(const QueryDataType dataType) {
  results_ = createSingularNullFromType(getFltEquivType(dataType));
}

void AggSqDiffSumEvaluator::initWithEmptyData(const QueryDataType dataType) {
  results_ = createSingularValueFromType(getFltEquivType(dataType));
}

/********************** DISTINCT evaluator *********************/
AggDistinctEvaluator::AggDistinctEvaluator(const AggDistinctOp* prnt_xform_op)
    : ThrustOpEvaluator(prnt_xform_op, 0) {}
AggDistinctEvaluator::AggDistinctEvaluator(const AggDistinctOp* prnt_xform_op,
                                           const int64_t invalid_key)
    : ThrustOpEvaluator(prnt_xform_op, invalid_key) {}

OpType AggDistinctEvaluator::getOpType() const {
  return AggDistinctOp::operatorType();
}

namespace {
template <typename T>
struct DistinctResultsUnion {
  static std::vector<T> apply(std::vector<OpEvaluatorShPtr>& evaluator_data,
                              AnyDataType& currval) {
    std::vector<T> tmpvec1, tmpvec2;
    std::vector<T>*resultptr = &tmpvec1, *prevresultptr = &tmpvec2;

    CHECK(currval.isVector());
    auto& currresultvec = currval.getVectorRef<T>();

    auto currelemitr = evaluator_data.begin();
    if (++currelemitr != evaluator_data.end()) {
      auto opptr = currelemitr->get();
      CHECK(opptr);
      const auto& results = opptr->getResults();
      CHECK_EQ(results.size(), 1u);
      const auto val = results[0];
      CHECK(val);
      CHECK(val->isVector());
      CHECK(currval.getType() == val->getType())
          << "currval: " << currval.getType() << ", val: " << val->getType();
      auto& distinctresultvec = val->getVectorRef<T>();
      std::set_union(currresultvec.begin(),
                     currresultvec.end(),
                     distinctresultvec.begin(),
                     distinctresultvec.end(),
                     std::back_inserter(*resultptr));

      while (++currelemitr != evaluator_data.end()) {
        // swap, but handle the original results - doing this to avoid a copy
        std::swap(resultptr, prevresultptr);
        opptr = currelemitr->get();
        CHECK(opptr);
        const auto& results = opptr->getResults();
        CHECK_EQ(results.size(), 1u);
        const auto val = results[0];
        CHECK(val);
        CHECK(val->isVector());
        CHECK(currval.getType() == val->getType())
            << "currval: " << currval.getType() << ", val: " << val->getType();
        auto& distinctresultvec = val->getVectorRef<T>();
        resultptr->clear();
        std::set_union(prevresultptr->begin(),
                       prevresultptr->end(),
                       distinctresultvec.begin(),
                       distinctresultvec.end(),
                       std::back_inserter(*resultptr));
      }
    }

    return *resultptr;
  }
};

AggDataList createEmptyVectorData(const QueryDataType dataType) {
  switch (dataType) {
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
                               to_string(dataType));
  }
  return {};
}

}  // namespace

OpEvaluatorShPtr AggDistinctEvaluator::mergeEvaluators(
    std::vector<OpEvaluatorShPtr>& evaluator_data) {
  auto elemitr = evaluator_data.begin();
  auto op_eval = *elemitr;
  CHECK(op_eval);
  // NOTE: a valid result in op will be checked in op.getResult()
  auto opresults = op_eval->getResults();
  CHECK_EQ(opresults.size(), 1u);
  CHECK(opresults[0]);
  switch (opresults[0]->getType()) {
    case QueryDataType::INT:
      opresults[0]->set(
          DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::INT>::type>::apply(
              evaluator_data, *(opresults[0])));
      break;
    case QueryDataType::UINT:
      opresults[0]->set(
          DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::UINT>::type>::apply(
              evaluator_data, *(opresults[0])));
      break;
    case QueryDataType::FLOAT:
      opresults[0]->set(
          DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::FLOAT>::type>::apply(
              evaluator_data, *(opresults[0])));
      break;
    case QueryDataType::DOUBLE:
      opresults[0]->set(
          DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::DOUBLE>::type>::apply(
              evaluator_data, *(opresults[0])));
      break;
    case QueryDataType::UINT64:
      opresults[0]->set(
          DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::UINT64>::type>::apply(
              evaluator_data, *(opresults[0])));
      break;
    case QueryDataType::INT64:
      opresults[0]->set(
          DistinctResultsUnion<QueryDataTypeSelector<QueryDataType::INT64>::type>::apply(
              evaluator_data, *(opresults[0])));
      break;
    default:
      CHECK(false) << opresults[0]->getType();
      break;
  }
  return op_eval;
}

void AggDistinctEvaluator::validateData(const AggDataList& data) {
  checkSingleValueResults(data);
  CHECK(data[0]->isVector());
}

void AggDistinctEvaluator::initWithEmptyData(const QueryDataType dataType) {
  results_ = createEmptyVectorData(dataType);
}

void AggDistinctEvaluator::initWithNullData(const QueryDataType dataType) {
  initWithEmptyData(dataType);
}

/*************** DISTINCT_HISTOGRAM evaluation *****************/
decltype(AggDistinctHistogramProps::approximate)
AggDistinctHistogramProps::getApproximateFromJSONObj(const JSONLocation& json_loc) {
  CHECK(json_loc.isObject());

  std::remove_const<decltype(num_bins)>::type json_approx = defaultApproximate();
  const auto approx_loc = json_loc.getMember(JSONSchema_v1::Xform::kApproximateProp);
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
  const auto numbins_loc = json_loc.getMember(JSONSchema_v1::Xform::kNumBinsProp);
  if (numbins_loc.isValid()) {
    RUNTIME_EX_ASSERT(numbins_loc.isUint(),
                      RapidJSONUtils::createJsonParseError(
                          numbins_loc,
                          "The \"" + std::string(JSONSchema_v1::Xform::kNumBinsProp) +
                              "\" aggregator property must be an integer."));

    json_num_bins = numbins_loc.getUint();
    RUNTIME_EX_ASSERT(json_num_bins >= 1 && json_num_bins <= 10000,
                      RapidJSONUtils::createJsonParseError(
                          numbins_loc,
                          "The \"" + std::string(JSONSchema_v1::Xform::kNumBinsProp) +
                              "\" aggregator property must be between 1 and 10000."));
  }

  return json_num_bins;
}

AggDistinctHistogramProps::AggDistinctHistogramProps(const bool in_approximate,
                                                     const size_t in_num_bins)
    : approximate(in_approximate), num_bins(in_num_bins) {
  _validate();
}

AggDistinctHistogramProps::AggDistinctHistogramProps(const JSONLocation& json_loc)
    : AggDistinctHistogramProps(getApproximateFromJSONObj(json_loc),
                                getNumBinsFromJSONObj(json_loc)) {}

void AggDistinctHistogramProps::_validate() {
  if (num_bins == 0 || num_bins > 10000) {
    throw std::runtime_error("num bins must be in the range 1-10000");
  }
}

AggDistinctHistogramProps::AggDistinctHistogramProps(
    const std::vector<AnyDataType>& deserializedProps)
    : AggDistinctHistogramProps() {
  CHECK_EQ(deserializedProps.size(), 2u);
  CHECK(deserializedProps[0].getType() == QueryDataType::BOOL);
  CHECK(deserializedProps[1].getType() == QueryDataType::UINT);
  const_cast<bool&>(approximate) = deserializedProps[0].getVal<bool>();
  const_cast<size_t&>(num_bins) = deserializedProps[1].getVal<size_t>();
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
    const AggDistinctHistogramOp* prnt_xform_op)
    : ThrustOpEvaluator(prnt_xform_op, 0), props_() {}
AggDistinctHistogramEvaluator::AggDistinctHistogramEvaluator(
    const AggDistinctHistogramOp* prnt_xform_op,
    const int64_t invalid_key)
    : ThrustOpEvaluator(prnt_xform_op, invalid_key), props_() {}

AggDistinctHistogramEvaluator::AggDistinctHistogramEvaluator(
    const AggDistinctHistogramOp* prnt_xform_op,
    const int64_t invalid_key,
    const AggDistinctHistogramProps& props)
    : ThrustOpEvaluator(prnt_xform_op, invalid_key), props_(props) {}

AggDistinctHistogramEvaluator::AggDistinctHistogramEvaluator(
    const AggDistinctHistogramOp* prnt_xform_op,
    const std::vector<AnyDataType>& deserializedProps)
    : ThrustOpEvaluator(prnt_xform_op, 0), props_(deserializedProps) {}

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
    const auto cnt_max = static_cast<uint32_t>(std::numeric_limits<int32_t>::max());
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
      AnyDataType& currval,
      AnyDataType& currcnt) {
    std::vector<T> tmpvec1, tmpvec2;
    std::vector<uint32_t> tmpcnt1, tmpcnt2;
    std::vector<T>*result_ptr = &tmpvec1, *prev_result_ptr = &tmpvec2;
    std::vector<uint32_t>*result_cnt_ptr = &tmpcnt1, *prev_result_cnt_ptr = &tmpcnt2;

    CHECK(currval.isVector());
    CHECK(currcnt.isVector());
    CHECK_EQ(currval.size(), currcnt.size());
    auto& curr_result_vec = currval.getVectorRef<T>();

    const bool is_cnt_unsigned = currcnt.getType() == QueryDataType::UINT;
    auto curr_result_cnt_vec =
        (is_cnt_unsigned ? &currcnt.getVectorRef<uint32_t>()
                         : reinterpret_cast<const std::vector<uint32_t>*>(
                               &currcnt.getVectorRef<int32_t>()));

    // TODO(croot): find a faster merge routine, either multi-threaded
    // or using GPU (via thrust presumably)

    auto currelemitr = evaluator_data.begin();
    if (++currelemitr != evaluator_data.end()) {
      auto opptr = *currelemitr;
      CHECK(opptr);
      const auto& results = opptr->getResults();
      CHECK_EQ(results.size(), 2u);
      const auto val = results[0];
      const auto cnt = results[1];
      CHECK(val);
      CHECK(val->isVector());
      CHECK(cnt);
      CHECK(cnt->isVector());
      CHECK_EQ(val->size(), cnt->size());
      CHECK(currval.getType() == val->getType())
          << "currval: " << currval.getType() << ", val: " << val->getType();
      CHECK(currcnt.getType() == cnt->getType())
          << "currcnt: " << currcnt.getType() << ", cnt: " << cnt->getType();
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

      while (++currelemitr != evaluator_data.end()) {
        // swap, but handle the original results - doing this to avoid a copy
        std::swap(result_ptr, prev_result_ptr);
        std::swap(result_cnt_ptr, prev_result_cnt_ptr);
        opptr = *currelemitr;
        CHECK(opptr);
        const auto& results = opptr->getResults();
        CHECK_EQ(results.size(), 2u);
        const auto val = results[0];
        const auto cnt = results[1];
        CHECK(val);
        CHECK(val->isVector());
        CHECK(cnt);
        CHECK(cnt->isVector());
        CHECK_EQ(val->size(), cnt->size());
        CHECK(currval.getType() == val->getType())
            << "currval: " << currval.getType() << ", val: " << val->getType();
        CHECK(currcnt.getType() == cnt->getType())
            << "currcnt: " << currcnt.getType() << ", cnt: " << cnt->getType();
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
  auto elemitr = evaluator_data.begin();
  auto op_eval = *elemitr;
  CHECK(op_eval);
  // NOTE: a valid result in op will be checked in op.getResult()
  auto opresults = op_eval->getResults();
  CHECK_EQ(opresults.size(), 2u);
  CHECK(opresults[0]);
  CHECK(opresults[1]);
  CHECK(opresults[1]->getType() == QueryDataType::UINT ||
        opresults[1]->getType() == QueryDataType::INT);
  switch (opresults[0]->getType()) {
    case QueryDataType::INT: {
      const auto result = DistinctHistogramResultsUnion<
          QueryDataTypeSelector<QueryDataType::INT>::type>::apply_union(evaluator_data,
                                                                        *opresults[0],
                                                                        *opresults[1]);
      opresults[0]->set(std::move(result.first));
      opresults[1]->set(std::move(result.second));
      break;
    }
    case QueryDataType::UINT: {
      const auto result = DistinctHistogramResultsUnion<
          QueryDataTypeSelector<QueryDataType::UINT>::type>::apply_union(evaluator_data,
                                                                         *opresults[0],
                                                                         *opresults[1]);
      opresults[0]->set(std::move(result.first));
      opresults[1]->set(std::move(result.second));
      break;
    }
    case QueryDataType::FLOAT: {
      const auto result = DistinctHistogramResultsUnion<
          QueryDataTypeSelector<QueryDataType::FLOAT>::type>::apply_union(evaluator_data,
                                                                          *opresults[0],
                                                                          *opresults[1]);
      opresults[0]->set(std::move(result.first));
      opresults[1]->set(std::move(result.second));
      break;
    }
    case QueryDataType::DOUBLE: {
      const auto result = DistinctHistogramResultsUnion<
          QueryDataTypeSelector<QueryDataType::DOUBLE>::type>::apply_union(evaluator_data,
                                                                           *opresults[0],
                                                                           *opresults[1]);
      opresults[0]->set(std::move(result.first));
      opresults[1]->set(std::move(result.second));
      break;
    }
    case QueryDataType::UINT64: {
      const auto result = DistinctHistogramResultsUnion<
          QueryDataTypeSelector<QueryDataType::UINT64>::type>::apply_union(evaluator_data,
                                                                           *opresults[0],
                                                                           *opresults[1]);
      opresults[0]->set(std::move(result.first));
      opresults[1]->set(std::move(result.second));
      break;
    }
    case QueryDataType::INT64: {
      const auto result = DistinctHistogramResultsUnion<
          QueryDataTypeSelector<QueryDataType::INT64>::type>::apply_union(evaluator_data,
                                                                          *opresults[0],
                                                                          *opresults[1]);
      opresults[0]->set(std::move(result.first));
      opresults[1]->set(std::move(result.second));
      break;
    }
    default:
      CHECK(false) << opresults[0]->getType();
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

void AggDistinctHistogramEvaluator::initWithEmptyData(const QueryDataType dataType) {
  results_ = createEmptyVectorData(dataType);
  results_.push_back(std::make_shared<AnyDataType>(std::vector<uint32_t>()));
}

void AggDistinctHistogramEvaluator::initWithNullData(const QueryDataType dataType) {
  initWithEmptyData(dataType);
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
    double curridx(0);
    auto population_size_d = static_cast<double>(population_size);
    double quantile_diff =
        (population_size_d - 1) / std::max(static_cast<double>(props.num_quantiles), 1.0);
    double curr_quantile = quantile_diff;
    double quantile_idx = std::floor(curr_quantile);
    bool finished = false;
    for (size_t i = 0; i < distinct_cnts.size() && !finished; ++i) {
      curridx += static_cast<double>(distinct_cnts[i]);
      while (quantile_idx < curridx) {
        auto value0 = distinct_vals.getValAtIndex<T>(i);
        if (quantile_idx + 1 == curridx) {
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
    const std::vector<std::shared_ptr<AnyDataType>>& distinctresult,
    const AggQuantileProps& props) {
  const std::vector<uint32_t>* cntvec;
  if (distinctresult[1]->getType() == QueryDataType::UINT) {
    cntvec = &distinctresult[1]->getVectorRef<uint32_t>();
  } else {
    // TODO(croot): we should be assured that all values in the int case (which is
    // created due to sql_types not having an unsigned int version, so can't convert to
    // unsigned int during distributed) are > 0. But should we check? And should we
    // check that they're all < min<int>?
    cntvec = reinterpret_cast<const std::vector<uint32_t>*>(
        &distinctresult[1]->getVectorRef<int32_t>());
  }
  uint64_t sum(0);
  for (const auto& itemcnt : *cntvec) {
    CHECK_GT(itemcnt, 0u) << itemcnt;
    CHECK_LE(itemcnt, static_cast<uint32_t>(std::numeric_limits<int32_t>::max()))
        << itemcnt;
    sum += itemcnt;
  }

  if (!sum) {
    // TODO(croot): how should we appropriately handle the case where we're trying to
    // calculate the median/quantile on empty data
    return {std::make_shared<AnyDataType>(std::vector<int>())};
  } else {
    switch (distinctresult[0]->getType()) {
      case QueryDataType::INT:
      case QueryDataType::UINT:
      case QueryDataType::FLOAT:
        return {std::make_shared<AnyDataType>(getQuantilesFromDistinctHistogram<float>(
            *distinctresult[0], *cntvec, sum, props))};
        break;
      case QueryDataType::INT64:
      case QueryDataType::UINT64:
      case QueryDataType::DOUBLE:
        return {std::make_shared<AnyDataType>(getQuantilesFromDistinctHistogram<double>(
            *distinctresult[0], *cntvec, sum, props))};
        break;
      default:
        throw std::runtime_error("Data of type " +
                                 to_string(distinctresult[0]->getType()) +
                                 ". Only single-value types are currently supported "
                                 "for calculating median.");
    }
  }
  CHECK(false);
  return {};
}
}  // namespace

AggQuantileEvaluator::AggQuantileEvaluator(const AggQuantileOp* prnt_xform_op)
    : ThrustDepResultOpEvaluator(prnt_xform_op), props_() {}
AggQuantileEvaluator::AggQuantileEvaluator(const AggQuantileOp* prnt_xform_op,
                                           const AggQuantileProps& props)
    : ThrustDepResultOpEvaluator(prnt_xform_op), props_(props) {}

OpType AggQuantileEvaluator::getOpType() const {
  return AggQuantileOp::operatorType(props_.num_quantiles == 2 &&
                                     !props_.include_extrema);
}

void AggQuantileEvaluator::initWithEmptyData(const QueryDataType dataType) {
  // this should not be called
  CHECK(false);
}

void AggQuantileEvaluator::initWithNullData(const QueryDataType dataType) {
  initWithEmptyData(dataType);
}

OpEvaluatorShPtr AggQuantileEvaluator::create(
    const AggQuantileOp* prnt_xform_op,
    Data_Namespace::DataMgr& data_mgr,
    const std::unordered_map<std::string, OpEvaluatorShPtr>& dependencyResults,
    const std::string& distincthistogramattr,
    const AggQuantileProps& props) {
  std::shared_ptr<AggQuantileEvaluator> evalop(
      new AggQuantileEvaluator(prnt_xform_op, props));

  auto distinctitr = dependencyResults.find(distincthistogramattr);
  CHECK(distinctitr != dependencyResults.end());

  // NOTE: not checking that varresult are defined
  // because the getResult() call does that
  const auto& distinctresult = distinctitr->second->getResults();
  CHECK_EQ(distinctresult.size(), 2u);
  CHECK(distinctresult[0]);
  CHECK(distinctresult[1]);
  CHECK(distinctresult[0]->isVector());
  CHECK(distinctresult[1]->isVector());
  CHECK_EQ(distinctresult[0]->size(), distinctresult[1]->size());
  CHECK(distinctresult[1]->getType() == QueryDataType::UINT ||
        distinctresult[1]->getType() == QueryDataType::INT)
      << distinctresult[1]->getType();

#ifdef HAVE_CUDA
  const size_t min_size_for_thrust =
      50000;  // 50K seems like a good middleground # to determine when to
              // use thrust. On my machine, thrust started winning with about 200K
              // values, but my machine has Intel Xeon E5-1650 w/ 3.5GHz and 6 cores.
              // 50K seemed like a good middle-ground value to handle slower processors.
              // TODO(croot): make this dynamic or system-dependent?
  if (distinctresult[0]->size() > min_size_for_thrust) {
    // NOTE: we're not running this through the evaluateThrustOperatorFromDepResults()
    // call because that evaluator is intended to be run for operators that are
    // merge-able in distributed mode. Quantiles are not merge-able as they require all
    // the merged histogram results up front, so no merging is necessary. That means,
    // when we get to this point, all the data required should be available.

    auto& cudaCtxVector = data_mgr.getCudaMgr()->getDeviceContexts();
    // TODO(croot): have a better metric for which gpu to use here
    // Use the one with less gpu memory?
    // Defaulting to the first for now.
    CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cudaCtxVector[0]), 0);
    evalop->setExecutionContext(
        std::make_unique<DataMgrThrustContext>(ThrustAllocator(&data_mgr, 0)));
    evalop->runOpFromHistogramResults(distinctresult);
  } else {
    evalop->results_ =
        buildQuantileResultFromDistinctHistogramResults(distinctresult, props);
  }
#else
  evalop->results_ =
      buildQuantileResultFromDistinctHistogramResults(distinctresult, props);
#endif
  return evalop;
}

#ifndef HAVE_CUDA
void AggQuantileEvaluator::runOpFromHistogramResults(
    const std::vector<std::shared_ptr<AnyDataType>>& distinct_histogram_results) {
  THROW_RUNTIME_EX("Quantile op parallel execution is not implemented yet without CUDA.");
}
#endif  // HAVE_CUDA

AggQuantileProps::AggQuantileProps(const uint16_t in_num_quantiles,
                                   const bool in_include_extrema,
                                   const bool in_approximate,
                                   const size_t in_num_bins)
    : AggDistinctHistogramOp::Props(in_approximate, in_num_bins)
    , num_quantiles(in_num_quantiles)
    , include_extrema(in_include_extrema) {
  _validate();
}

AggQuantileProps::AggQuantileProps(const JSONLocation& json_loc)
    : AggDistinctHistogramOp::Props(json_loc)
    , num_quantiles(getNumQuantilesFromJSONObj(json_loc))
    , include_extrema(getIncludeExtremaFromJSONObj(json_loc)) {
  _validate();
}

void AggQuantileProps::_validate() {
  if (num_quantiles == 0 || num_quantiles > 1000) {
    throw std::runtime_error("num quantiles must be in the range 1-1000");
  }
}

decltype(AggQuantileProps::num_quantiles) AggQuantileProps::getNumQuantilesFromJSONObj(
    const JSONLocation& json_loc) {
  CHECK(json_loc.isObject());

  const auto optype_loc = json_loc.getMember(JSONSchema_v1::Xform::kTypeProp);
  CHECK(optype_loc.isValid()) << RapidJSONUtils::getPointerPath(json_loc.getPathRef());
  CHECK(optype_loc.isString());
  const auto whichOp =
      static_cast<OpType>(convertStringToOpTypeEnum(optype_loc.getString()));
  CHECK(whichOp == OpType::QUANTILE || whichOp == OpType::MEDIAN) << whichOp;

  unsigned int num_quantiles = 2;
  const auto numquant_loc = json_loc.getMember(JSONSchema_v1::Xform::kNumQuantilesProp);
  if (whichOp == OpType::MEDIAN) {
    RUNTIME_EX_ASSERT(
        !numquant_loc.isValid(),
        RapidJSONUtils::createJsonParseError(
            numquant_loc,
            "The median aggregator operator " +
                RapidJSONUtils::getObjAsString(json_loc.getValueRef()) +
                " must not contain a \"" +
                std::string(JSONSchema_v1::Xform::kNumQuantilesProp) +
                "\" property. That is reserved for quantile operators. The number of "
                "quantiles for a median is always 2, so there's no need to declare \"" +
                std::string(JSONSchema_v1::Xform::kNumQuantilesProp) + "\"."));
  } else {
    RUNTIME_EX_ASSERT(
        numquant_loc.isValid() && numquant_loc.isUint() &&
            (num_quantiles = numquant_loc.getUint()) >= 1 && num_quantiles <= 1000,
        RapidJSONUtils::createJsonParseError(
            numquant_loc,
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

  const auto optype_loc = json_loc.getMember(JSONSchema_v1::Xform::kTypeProp);
  CHECK(optype_loc.isValid()) << RapidJSONUtils::getPointerPath(json_loc.getPathRef());
  CHECK(optype_loc.isString()) << RapidJSONUtils::getPointerPath(optype_loc.getPathRef());
  const auto whichOp =
      static_cast<OpType>(convertStringToOpTypeEnum(optype_loc.getString()));
  CHECK(whichOp == OpType::QUANTILE || whichOp == OpType::MEDIAN) << whichOp;

  bool include_extrema = defaultIncludeExtrema();
  const auto incextrema_loc =
      json_loc.getMember(JSONSchema_v1::Xform::kIncludeExtremaProp);
  if (incextrema_loc.isValid()) {
    RUNTIME_EX_ASSERT(
        whichOp != OpType::MEDIAN,
        RapidJSONUtils::createJsonParseError(
            incextrema_loc,
            "The \"" + std::string(JSONSchema_v1::Xform::kIncludeExtremaProp) +
                "\" property for the median aggregator operator is "
                "reserverd for quantile operators. For median operators, the extrema "
                "is "
                "not calculated."));

    RUNTIME_EX_ASSERT(
        incextrema_loc.isBool(),
        RapidJSONUtils::createJsonParseError(
            incextrema_loc,
            "The \"" + std::string(JSONSchema_v1::Xform::kIncludeExtremaProp) +
                "\" property for the quantile aggregator operator " +
                RapidJSONUtils::getObjAsString(json_loc.getValueRef()) +
                " must be a boolean."));
    include_extrema = incextrema_loc.getBool();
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
AggTopBottomKEvaluator::AggTopBottomKEvaluator(const AggTopBottomKOp* prnt_xform_op)
    : ThrustDepResultOpEvaluator(prnt_xform_op), asc_(false), k_(0) {}
AggTopBottomKEvaluator::AggTopBottomKEvaluator(const AggTopBottomKOp* prnt_xform_op,
                                               const bool ascending,
                                               const uint16_t k)
    : ThrustDepResultOpEvaluator(prnt_xform_op), asc_(ascending), k_(k) {}

OpType AggTopBottomKEvaluator::getOpType() const {
  return AggTopBottomKOp::operatorType(asc_);
}

OpEvaluatorShPtr AggTopBottomKEvaluator::mergeEvaluators(
    std::vector<OpEvaluatorShPtr>& evaluator_data) {
  THROW_RUNTIME_EX("TopK/BottomK merging is to be implemented.");
  return nullptr;
}

void AggTopBottomKEvaluator::validateData(const AggDataList& data) {
  checkSingleValueResults(data);
  CHECK(data[0]->isVector());
}

void AggTopBottomKEvaluator::initWithEmptyData(const QueryDataType dataType) {
  results_ = createEmptyVectorData(dataType);
}

void AggTopBottomKEvaluator::initWithNullData(const QueryDataType dataType) {
  initWithEmptyData(dataType);
}

}  // namespace thrust
}  // namespace QueryRenderer
