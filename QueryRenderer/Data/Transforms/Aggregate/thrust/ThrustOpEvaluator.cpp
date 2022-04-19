#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpEvaluator.h"

#include "QueryRenderer/Utils/AnyDataType.h"
#include "QueryRenderer/Utils/thrust/ThrustBufferColumn.h"

namespace QueryRenderer {

void ThrustOpEvaluatorUtils::checkSingleValueResults(const AggDataList& results) {
  CHECK_EQ(results.size(), 1u);
  CHECK(results[0] != nullptr);
}

void ThrustOpEvaluatorUtils::checkSingleValueResultsForMerge(
    const AggDataList& results1,
    const AggDataList& results2) {
  CHECK_EQ(results1.size(), 1u);
  CHECK_EQ(results2.size(), results1.size());
  CHECK(results1[0] != nullptr);
  CHECK(results2[0] != nullptr);
}

AggDataList ThrustOpEvaluatorUtils::createEmptyVectorType(const QueryDataType data_type) {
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

namespace {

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

AggDataList ThrustOpEvaluator::runOp(DataMgrThrustContext& thrust_context,
                                     ThrustOpEvaluator& op_evaluator,
                                     InteropBufferInfo interop_buffer_info,
                                     const LayoutAttrInfo& input_info) {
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
    return op_evaluator.runOp(
        thrust_context, interop_buffer_info, input_info, dataType, key_col);
  } catch (std::bad_alloc& err) {
    throw gfx::OutOfGpuMemoryError(err.what());
  } catch (::thrust::system_error& err) {
    throw std::runtime_error(err.what());
  }
}

void ThrustCountOpEvaluator::mergeResults(const AggDataList& results) {
  ThrustOpEvaluatorUtils::checkSingleValueResultsForMerge(results_, results);
  *(results_[0]) += *(results[0]);
}

void ThrustCountOpEvaluator::validateResults() const {
  ThrustOpEvaluatorUtils::checkSingleValueResults(results_);
  CHECK(!results_[0]->isVector());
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

AggDataList ThrustDepResultOpEvaluator::runOpFromDepResults(
    DataMgrThrustContext& thrust_context,
    const OpEvaluatorShPtr& dep_op) {
  CHECK(dep_op);
  CHECK(false) << "Thrust op evaluation for operator " << getOpType()
               << " with dependency " << dep_op->getOpType() << "is not supported.";
  return {};
}

}  // namespace QueryRenderer
