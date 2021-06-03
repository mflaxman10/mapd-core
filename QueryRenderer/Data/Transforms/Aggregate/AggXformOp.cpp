#include "QueryRenderer/Data/Transforms/Aggregate/AggXformOp.h"

#include <boost/algorithm/string.hpp>

#include "CudaMgr/CudaMgr.h"
#include "DataMgr/Allocators/ThrustAllocator.h"
#include "DataMgr/DataMgr.h"
#include "QueryRenderer/Data/Transforms/BaseXform.h"
#include "QueryRenderer/Data/Transforms/Utils.h"
#include "QueryRenderer/Data/Utils.h"
#include "QueryRenderer/QueryDataLayout.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Utils/TypeUtils.h"
#include "Shared/thread_count.h"
#ifdef HAVE_CUDA
#include "GfxInterop/Utils/CudaErrorCheck.h"
#endif  // HAVE_CUDA

namespace QueryRenderer {

using ::gfx::BufferAttrType;
using ::gfx::BufferLayoutShPtr;
using ::gfx::BufferLayoutType;

namespace {

void validate_data_layout_for_thrust(const AggOp* curr_op,
                                     const std::string& attr,
                                     const gfx::BufferLayoutShPtr& data_layout) {
  CHECK(curr_op && data_layout && data_layout->hasAttribute(attr));

  switch (data_layout->getLayoutType()) {
    case BufferLayoutType::kInterleaved: {
      auto& attr_info = data_layout->getAttributeInfo(attr);
      auto stride = static_cast<int>(data_layout->getNumBytesPerItem());
      auto byte_sz = attr_info.type_info->numBytes();

      if (attr_info.offset % byte_sz != 0) {
        throw std::runtime_error(
            "An invalid alignment of the data buffer containing the attribute \"" + attr +
            "\" exists. The attribute's GL type is: " +
            attr_info.type_info->declString() + " which has a byte size of " +
            std::to_string(byte_sz) + " which does not align with its offset " +
            std::to_string(attr_info.offset) +
            " in the buffer. The offset must be divisible by the attribute's byte size.");
      }

      if (stride % byte_sz != 0) {
        throw std::runtime_error(
            "An invalid alignment of the data buffer containing the attribute \"" + attr +
            "\" exists. The attribute's GL type is: " +
            attr_info.type_info->declString() + " which has a byte size of " +
            std::to_string(byte_sz) +
            " which does not align with the stride: " + std::to_string(stride) +
            ". The stride must be divisible by the attribute's byte size.");
      }

      // NOTE: attrs in interleaved layouts are always retrieved in offset ascending order
      // when retrieved by ascending index
      int start_offset = 0;
      for (int i = 0; i < data_layout->numAttributes(); ++i) {
        auto info = (*data_layout)[i];
        auto num_bytes = info.type_info->numBytes();
        auto byte_diff = info.offset + info.type_info->numComponentBytes() - start_offset;
        if (byte_diff > byte_sz) {
          if (byte_diff % byte_sz != 0) {
            throw std::runtime_error(
                "An invalid alignment of the data buffer containing the attribute \"" +
                attr + "\" exists. The attribute's GL type is: " +
                attr_info.type_info->declString() + " which has a byte size of " +
                std::to_string(byte_sz) + " but it does not align with the attribute \"" +
                info.name + "\" which has an offset of " + std::to_string(info.offset) +
                " and a component byte size of " +
                std::to_string(info.type_info->numComponentBytes()) +
                " in the buffer. The offset must be divisible by the attribute's byte "
                "size.");
          }
        } else if (byte_diff < byte_sz) {
          CHECK_EQ((byte_sz < num_bytes ? num_bytes % byte_sz : byte_sz % num_bytes), 0u)
              << "Invalid layout: " << attr_info.name << ": "
              << attr_info.type_info->declString() << ", " << info.name << ": "
              << info.type_info->declString();
        }

        start_offset += ((info.offset + num_bytes - start_offset) / byte_sz) * byte_sz;
      }

      if (start_offset != stride) {
        std::vector<std::string> attrs;
        for (int i = 0; i < data_layout->numAttributes(); ++i) {
          auto info = (*data_layout)[i];
          attrs.push_back(info.name);
        }
        CHECK(false) << "Invalid layout: " << attr_info.name << ": "
                     << attr_info.type_info->declString() << ", "
                     << ::boost::algorithm::join(attrs, ", ");
      }
      break;
    }
    case BufferLayoutType::kSequential:
    case BufferLayoutType::kCustom:
      throw std::runtime_error("Data layouts of type " +
                               to_string(data_layout->getLayoutType()) +
                               " are not currently supported for aggregation operators.");
      break;
  }
}

void validate_num_or_dict_encoded_str_input(const QueryDataTableShPtr& in_data,
                                            const LayoutAttrInfoSet& inputs,
                                            const AggOp* curr_op) {
  auto data = std::dynamic_pointer_cast<BaseQueryDataTableSQLJSON>(in_data);
  if (data) {
    for (auto const& input_info : inputs) {
      auto query_data_layout = getDataLayoutForAttribute(in_data, input_info.attr_name);
      CHECK(query_data_layout);
      auto const& type_info =
          query_data_layout->getAttrSQLTypeInfoRef(input_info.attr_name);
      RUNTIME_EX_ASSERT(
          type_info.is_number() ||
              (type_info.is_string() && type_info.get_compression() == kENCODING_DICT),
          "Input \"" + input_info.attr_name + "\" is of type " +
              type_info.get_type_name() +
              ". Only numeric types and dict-encoded strings are currently supported as "
              "inputs for "
              "aggregate transform operator " +
              to_string(curr_op->getOpType()) + ".");
    }
  } else {
    XformOp::validateNumericGLType(in_data, inputs, curr_op);
  }
}

/**
 * Prepends additional tracking information to an existing exception's error message for
 * logging. It manages this by rethrowing the existing exception (passed as an
 * std::exception_ptr) to capture std::exception objects and grabs the error strings via
 * the std::exception::what() method.
 */
inline void log_agg_info_and_throw(const XformOp& op,
                                   const std::string& file,
                                   const int lineno,
                                   std::exception_ptr eptr) {
  // Attempting to grab the error msg via the std::exception::what() method.
  // The only way to retrive this via a std::exception_ptr is to rethrow. Casting
  // std::exception_ptr to the exception type you're expecting doesn't seem to work.
  //
  // std::exception_ptr is used because we want to maintain the original exception type to
  // rethrow.
  try {
    std::rethrow_exception(eptr);
  } catch (OpEmptyDataError& err) {
    // noop, we'll ignore this and allow exception handlers further up the chain to handle
    // this exception
  } catch (std::exception& err) {
    LOG(ERROR) << std::string(op)
               << ": Got an error during operator evaluation: " << err.what() << " "
               << gfx::RenderError::formatFileLineString(file, std::to_string(lineno));
  }
  std::rethrow_exception(eptr);
}

#define LOG_AGG_INFO_AND_THROW(op) \
  log_agg_info_and_throw(op, __FILE__, __LINE__, std::current_exception());

template <typename AggOpClass, typename... Targs>
const XformOp::EvalResult evaluateThrustOperatorFromDepResults(
    AggOpClass* agg_op,
    const XformShPtr& parent_xform,
    const LayoutAttrInfoSet& inputs,
    Data_Namespace::DataMgr& data_mgr,
    QueryRendererContext& ctx,
    const std::string& evaluator_name,
    const bool must_have_data,
    const OpEvaluatorShPtr& dep_op,
    Targs&&... Fargs) {
  CHECK(parent_xform);
  CHECK_EQ(inputs.size(), 1u);
  auto const input_itr = inputs.begin();
  OpEvaluatorShPtr op_eval;
  bool eval_finished = true;

  try {
    std::string serialized_op_str;
    auto const is_distrib_render = ctx.isLeafRender() || ctx.isAggregatorRender();
    if (is_distrib_render &&
        ctx.hasAggData(evaluator_name,
                       parent_xform->getSourceDataTableName(),
                       input_itr->attr_name,
                       (serialized_op_str = XformOp::serializeOperatorProps(agg_op)),
                       QueryRendererContext::DistribDataAggMode::kPostAggregation)) {
      auto const& data =
          ctx.getAggData(evaluator_name,
                         parent_xform->getSourceDataTableName(),
                         input_itr->attr_name,
                         serialized_op_str,
                         QueryRendererContext::DistribDataAggMode::kPostAggregation);
      op_eval = ThrustOpEvaluator::createEvaluatorFromData(agg_op, data);
    } else {
      CHECK(dep_op);
      auto const& results = dep_op->getResults();
      if (results.size()) {
#ifdef HAVE_CUDA
        auto& cuda_ctx_vector = data_mgr.getCudaMgr()->getDeviceContexts();
        // TODO(croot): have a better metric for which gpu to use here
        // Use the one with less gpu memory?
        // Defaulting to the first for now.
        CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cuda_ctx_vector[0]), 0);
#endif  // HAVE_CUDA

        op_eval = ThrustDepResultOpEvaluator::createEvaluator(
            agg_op,
            dep_op,
            std::make_unique<DataMgrThrustContext>(ThrustAllocator(&data_mgr, 0)),
            Fargs...);

        if (is_distrib_render) {
          ctx.setAggData(evaluator_name,
                         parent_xform->getSourceDataTableName(),
                         input_itr->attr_name,
                         serialized_op_str,
                         op_eval->getResults(),
                         ctx.isAggregatorRender()
                             ? QueryRendererContext::DistribDataAggMode::kPostAggregation
                             : QueryRendererContext::DistribDataAggMode::kPreAggregation);
          eval_finished = ctx.isAggregatorRender();
        }
      } else if (!must_have_data) {
        op_eval = ThrustOpEvaluator::createEmptyEvaluator(agg_op, *input_itr);
      } else {
        throw OpEmptyDataError("There is no data for operator " +
                               to_string(agg_op->getOpType()) + ".");
      }
    }
  } catch (...) {
    LOG_AGG_INFO_AND_THROW(*agg_op);
  }
  return {eval_finished, op_eval};
}

template <typename AggOpClass, typename... Targs>
const XformOp::EvalResult evaluateThrustOperator(AggOpClass* agg_op,
                                                 const XformShPtr& parent_xform,
                                                 const LayoutAttrInfoSet& inputs,
                                                 Data_Namespace::DataMgr& data_mgr,
                                                 QueryRendererContext& ctx,
                                                 const std::string& evaluator_name,
                                                 InteropBufferMgr* mapped_buffers,
                                                 const bool must_have_data,
                                                 Targs&&... Fargs) {
  CHECK(parent_xform);
  CHECK_EQ(inputs.size(), 1u);
  auto const input_itr = inputs.begin();
  OpEvaluatorShPtr op_eval;
  bool eval_finished = true;
  auto const is_distrib_render = ctx.isLeafRender() || ctx.isAggregatorRender();

  try {
    std::string serialized_op_str;
    if (is_distrib_render &&
        ctx.hasAggData(evaluator_name,
                       parent_xform->getSourceDataTableName(),
                       input_itr->attr_name,
                       (serialized_op_str = XformOp::serializeOperatorProps(agg_op)),
                       QueryRendererContext::DistribDataAggMode::kPostAggregation)) {
      auto const& data =
          ctx.getAggData(evaluator_name,
                         parent_xform->getSourceDataTableName(),
                         input_itr->attr_name,
                         serialized_op_str,
                         QueryRendererContext::DistribDataAggMode::kPostAggregation);
      op_eval = ThrustOpEvaluator::createEvaluatorFromData(agg_op, data);
    } else {
      auto buffer_info = mapped_buffers->getThrustBuffersForAttrs(
          parent_xform->getInputDataTable(), inputs);
      if (buffer_info.size()) {
        CHECK_EQ(buffer_info.size(), 1u);
        auto itr = buffer_info.begin();
        if (itr->buffer_data_map.size()) {
          auto create_func =
              std::bind(ThrustOpEvaluator::createEvaluator<AggOpClass, Targs...>,
                        agg_op,
                        std::placeholders::_1,
                        std::placeholders::_2,
                        *itr,
                        std::forward<Targs>(Fargs)...);
          auto do_work = [&data_mgr, &create_func](auto const& gpu_item) {
#ifdef HAVE_CUDA
            auto& cuda_ctx_vector = data_mgr.getCudaMgr()->getDeviceContexts();
            CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cuda_ctx_vector[gpu_item.first]),
                                     gpu_item.first);
#endif  // HAVE_CUDA
            return create_func(std::make_unique<DataMgrThrustContext>(
                                   ThrustAllocator(&data_mgr, gpu_item.first)),
                               gpu_item.second);
          };
          if (itr->buffer_data_map.size() > 1) {
            std::vector<std::future<OpEvaluatorShPtr>> per_gpu_threads;
            for (auto& item : itr->buffer_data_map) {
              per_gpu_threads.push_back(std::async(std::launch::async, do_work, item));
            }

            std::vector<OpEvaluatorShPtr> thread_evaluators;
            for (auto& per_gpu_thread : per_gpu_threads) {
              thread_evaluators.push_back(per_gpu_thread.get());
            }
            op_eval = AggOpClass::Evaluator::mergeEvaluators(thread_evaluators);
          } else {
            op_eval = do_work(*(itr->buffer_data_map.begin()));
          }
        } else if (!must_have_data) {
          op_eval = ThrustOpEvaluator::createEmptyEvaluator(agg_op, *itr);
        } else {
          throw OpEmptyDataError("There is no data for operator " +
                                 to_string(agg_op->getOpType()) + ".");
        }

        if (is_distrib_render) {
          ctx.setAggData(evaluator_name,
                         parent_xform->getSourceDataTableName(),
                         itr->attr_name,
                         serialized_op_str,
                         op_eval->getResults(),
                         ctx.isAggregatorRender()
                             ? QueryRendererContext::DistribDataAggMode::kPostAggregation
                             : QueryRendererContext::DistribDataAggMode::kPreAggregation);
          eval_finished = ctx.isAggregatorRender();
        }
      } else {
        if (is_distrib_render) {
          eval_finished = false;
          ctx.setAggData(
              evaluator_name,
              parent_xform->getSourceDataTableName(),
              input_itr->attr_name,
              serialized_op_str,
              ThrustOpEvaluator::createNullEvaluator(agg_op, *input_itr)->getResults(),
              QueryRendererContext::DistribDataAggMode::kPreAggregation);
        } else if (!must_have_data) {
          op_eval = ThrustOpEvaluator::createEmptyEvaluator(agg_op, *input_itr);
        } else {
          throw OpEmptyDataError("There is no data for operator " +
                                 to_string(agg_op->getOpType()) + ".");
        }
      }
    }
  } catch (...) {
    LOG_AGG_INFO_AND_THROW(*agg_op);
  }
  return {eval_finished, op_eval};
}

}  // namespace

SQLTypeInfo AggOp::getOutputType() const {
  auto const parent_xform = parent_xform_.lock();
  CHECK(parent_xform);
  auto in_data = parent_xform->getInputDataTable();
  CHECK(in_data);
  CHECK_EQ(inputs_.size(), 1u);
  auto const itr = inputs_.begin();
  auto layout = getDataLayoutForAttribute(in_data, itr->attr_name);
  if (layout) {
    return layout->getAttrSQLTypeInfoRef(itr->attr_name);
  }
  return QueryDataLayout::render_type_to_sql_type(
      in_data->getAttributeGLType(itr->attr_name));
}

BufferAttrType AggOp::getOutputBufferAttrType() const {
  auto const parent_xform = parent_xform_.lock();
  CHECK(parent_xform);
  auto in_data = parent_xform->getInputDataTable();
  CHECK(in_data);
  CHECK_EQ(inputs_.size(), 1u);

  auto const itr = inputs_.begin();
  if (!in_data->hasAttribute(itr->attr_name)) {
    auto const& ctx = getRenderContext();
    CHECK(ctx.isAggregatorRender() || ctx.isLeafRender());
    auto layout = getDataLayoutForAttribute(in_data, itr->attr_name);
    CHECK(layout) << "attr: \"" << itr->attr_name << "\", op: " << to_string(getOpType());
    return layout->getBufferLayout()->getAttributeType(itr->attr_name);
  }
  return in_data->getAttributeGLType(itr->attr_name);
}

void AggOp::validateInputBuffers() {
  if (!visited_inputs_) {
    visited_inputs_ = std::make_shared<std::unordered_set<std::string>>();
  }
  for (auto& input : inputs_) {
    if (visited_inputs_->find(input.attr_name) == visited_inputs_->end()) {
      validate_data_layout_for_thrust(this, input.attr_name, input.buffer_layout);
      visited_inputs_->insert(input.attr_name);
    }
  }
}

/*********************** COUNT evaluation ***********************/
void AggCountOp::validateInputs() const {
  auto const parent_xform = parent_xform_.lock();
  CHECK(parent_xform);
  auto in_data = parent_xform->getInputDataTable();
  CHECK(in_data);
  validate_num_or_dict_encoded_str_input(in_data, inputs_, this);
}

const XformOp::EvalResult AggCountOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  return evaluateThrustOperator(this,
                                parent_xform_.lock(),
                                inputs_,
                                getDataMgr(),
                                getRenderContextNonConst(),
                                evaluator_name,
                                mapped_buffers,
                                false);
}

/*********************** VALID evaluation ***********************/
void AggValidOp::validateInputs() const {
  auto const parent_xform = parent_xform_.lock();
  CHECK(parent_xform);
  auto in_data = parent_xform->getInputDataTable();
  CHECK(in_data);
  validate_num_or_dict_encoded_str_input(in_data, inputs_, this);
}

const XformOp::EvalResult AggValidOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  return evaluateThrustOperator(this,
                                parent_xform_.lock(),
                                inputs_,
                                getDataMgr(),
                                getRenderContextNonConst(),
                                evaluator_name,
                                mapped_buffers,
                                false);
}

/*********************** MISSING evaluation ***********************/
void AggMissingOp::validateInputs() const {
  auto const parent_xform = parent_xform_.lock();
  CHECK(parent_xform);
  auto in_data = parent_xform->getInputDataTable();
  CHECK(in_data);
  validate_num_or_dict_encoded_str_input(in_data, inputs_, this);
}

const XformOp::EvalResult AggMissingOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  return evaluateThrustOperator(this,
                                parent_xform_.lock(),
                                inputs_,
                                getDataMgr(),
                                getRenderContextNonConst(),
                                evaluator_name,
                                mapped_buffers,
                                false);
}

/*********************** MIN evaluation ***********************/
const XformOp::EvalResult AggMinOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  return evaluateThrustOperator(this,
                                parent_xform_.lock(),
                                inputs_,
                                getDataMgr(),
                                getRenderContextNonConst(),
                                evaluator_name,
                                mapped_buffers,
                                true);
}

/*********************** MAX evaluation ***********************/
const XformOp::EvalResult AggMaxOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  return evaluateThrustOperator(this,
                                parent_xform_.lock(),
                                inputs_,
                                getDataMgr(),
                                getRenderContextNonConst(),
                                evaluator_name,
                                mapped_buffers,
                                true);
}

/*********************** SUM evaluation ***********************/
const XformOp::EvalResult AggSumOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  return evaluateThrustOperator(this,
                                parent_xform_.lock(),
                                inputs_,
                                getDataMgr(),
                                getRenderContextNonConst(),
                                evaluator_name,
                                mapped_buffers,
                                false);
}

/*********************** AVG evaluation ***********************/
OpEvaluatorShPtr AggAvgOp::Evaluator::create(
    const AggAvgOp* parent_xform_op,
    const XformOp::EvaluatedDepOpMap& dependency_results,
    const std::string& count_attr,
    const std::string& sum_attr) {
  auto op = std::make_shared<Evaluator>(parent_xform_op);

  auto cnt_itr = dependency_results.find(count_attr);
  auto sum_itr = dependency_results.find(sum_attr);
  CHECK(cnt_itr != dependency_results.end());
  CHECK(sum_itr != dependency_results.end());

  // NOTE: not checking that cntresult/sumresult are defined
  // because the getResult() call does that
  auto const& cnt_result = cnt_itr->second->getResults();
  auto const& sum_result = sum_itr->second->getResults();
  CHECK_EQ(cnt_result.size(), sum_result.size());
  CHECK_EQ(cnt_result.size(), 1u);
  CHECK(cnt_result[0]);
  CHECK(sum_result[0]);

  switch (sum_result[0]->getType()) {
    case QueryDataType::INT:
    case QueryDataType::UINT:
    case QueryDataType::FLOAT: {
      auto denom = cnt_result[0]->getVal<float>();
      CHECK_NE(denom, getNullValue<float>());
      if (!denom) {
        op->results_ = {
            std::make_shared<AnyDataType>(QueryDataType::FLOAT, getNullValue<float>())};
      } else {
        op->results_ = {std::make_shared<AnyDataType>(
            QueryDataType::FLOAT, sum_result[0]->getVal<float>() / denom)};
      }
      break;
    }
    case QueryDataType::INT64:
    case QueryDataType::UINT64:
    case QueryDataType::DOUBLE: {
      auto denom = cnt_result[0]->getVal<double>();
      CHECK_NE(denom, getNullValue<double>());
      if (!denom) {
        op->results_ = {
            std::make_shared<AnyDataType>(QueryDataType::DOUBLE, getNullValue<double>())};
      } else {
        op->results_ = {std::make_shared<AnyDataType>(
            QueryDataType::DOUBLE, sum_result[0]->getVal<double>() / denom)};
      }
      break;
    }
    default:
      throw std::runtime_error(
          "Data of type " + to_string(sum_result[0]->getType()) +
          ". Only single-value types are currently supported for calculating averages.");
  }

  return op;
}

SQLTypeInfo AggAvgOp::getOutputType() const {
  return getFloatEquivalentType(AggOp::getOutputType());
}

const XformOp::EvalResult AggAvgOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  try {
    return {
        true,
        Evaluator::create(this,
                          dependency_results,
                          dep_outputs.at(XformOp::serializeOpType(OpType::kCountValid)),
                          dep_outputs.at(XformOp::serializeOpType(OpType::kSum)))};
  } catch (...) {
    LOG_AGG_INFO_AND_THROW(*this);
  }
  return {true, nullptr};
}

/**************** SQDIFFSUM evaluation (variance dependency only) ******************/
SQLTypeInfo AggSqDiffSumOp::getOutputType() const {
  return getFloatEquivalentType(AggOp::getOutputType());
}

const XformOp::EvalResult AggSqDiffSumOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  auto avg_itr =
      dependency_results.find(dep_outputs.at(XformOp::serializeOpType(OpType::kAvg)));
  CHECK(avg_itr != dependency_results.end());
  CHECK(avg_itr->second);
  return evaluateThrustOperator(this,
                                parent_xform_.lock(),
                                inputs_,
                                getDataMgr(),
                                getRenderContextNonConst(),
                                evaluator_name,
                                mapped_buffers,
                                false,
                                avg_itr->second);
}

/****************** VARIANCE/VARIANCEP evaluation ******************/
OpEvaluatorShPtr AggVarianceOp::Evaluator::create(
    const AggVarianceOp* parent_xform_op,
    const XformOp::EvaluatedDepOpMap& dependency_results,
    const std::string& count_attr,
    const std::string& sq_diff_sum_attr,
    // if true, calculate population variance, otherwise sample variance
    const bool is_pop) {
  auto op = std::make_shared<Evaluator>(parent_xform_op, is_pop);

  auto cnt_itr = dependency_results.find(count_attr);
  auto sum_itr = dependency_results.find(sq_diff_sum_attr);
  CHECK(cnt_itr != dependency_results.end());
  CHECK(sum_itr != dependency_results.end());

  // NOTE: not checking that cntresult/sumresult are defined
  // because the getResult() call does that
  auto const& cnt_result = cnt_itr->second->getResults();
  auto const& sum_result = sum_itr->second->getResults();
  CHECK_EQ(cnt_result.size(), sum_result.size());
  CHECK_EQ(cnt_result.size(), 1u);
  CHECK(cnt_result[0]);
  CHECK(sum_result[0]);

  switch (sum_result[0]->getType()) {
    case QueryDataType::INT:
    case QueryDataType::UINT:
    case QueryDataType::FLOAT: {
      auto denom = cnt_result[0]->getVal<float>();
      auto numerator = sum_result[0]->getVal<float>();
      CHECK_NE(denom, getNullValue<float>());
      if (!denom || isNullValue(numerator)) {
        op->results_ = {
            std::make_shared<AnyDataType>(QueryDataType::FLOAT, getNullValue<float>())};
        break;
      }
      if (!is_pop) {
        denom -= 1;
      }
      float val = 0.0f;
      if (denom > 0) {
        val = numerator / denom;
      }
      op->results_ = {std::make_shared<AnyDataType>(QueryDataType::FLOAT, val)};
      break;
    }
    case QueryDataType::INT64:
    case QueryDataType::UINT64:
    case QueryDataType::DOUBLE: {
      auto denom = cnt_result[0]->getVal<double>();
      auto numerator = sum_result[0]->getVal<double>();
      CHECK_NE(denom, getNullValue<double>());
      if (!denom || isNullValue(numerator)) {
        op->results_ = {
            std::make_shared<AnyDataType>(QueryDataType::DOUBLE, getNullValue<double>())};
        break;
      }
      if (!is_pop) {
        denom -= 1;
      }
      double val = 0.0f;
      if (denom > 0) {
        val = numerator / denom;
      }
      op->results_ = {std::make_shared<AnyDataType>(QueryDataType::DOUBLE, val)};
      break;
    }
    default:
      throw std::runtime_error(
          "Data of type " + to_string(sum_result[0]->getType()) +
          ". Only floats & doubles are currently supported for calculating variance.");
  }

  return op;
}

SQLTypeInfo AggVarianceOp::getOutputType() const {
  return getFloatEquivalentType(AggOp::getOutputType());
}

const XformOp::EvalResult AggVarianceOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  try {
    return {
        true,
        Evaluator::create(this,
                          dependency_results,
                          dep_outputs.at(XformOp::serializeOpType(OpType::kCountValid)),
                          dep_outputs.at(XformOp::serializeOpType(OpType::kSQDiffSum)),
                          is_pop_)};
  } catch (...) {
    LOG_AGG_INFO_AND_THROW(*this);
  }
  return {true, nullptr};
}

/*********************** STDDEV evaluation ***********************/
OpEvaluatorShPtr AggStdDevOp::Evaluator::create(
    const AggStdDevOp* parent_xform_op,
    const XformOp::EvaluatedDepOpMap& dependency_results,
    const std::string& variance_attr,
    const bool is_pop) {
  auto eval_op = std::make_shared<Evaluator>(parent_xform_op, is_pop);

  auto variance_itr = dependency_results.find(variance_attr);
  CHECK(variance_itr != dependency_results.end());

  // NOTE: not checking that varresult are defined
  // because the getResult() call does that
  CHECK(variance_itr->second->getOpType() == AggVarianceOp::operatorType(is_pop));
  auto const& var_result = variance_itr->second->getResults();
  CHECK_EQ(var_result.size(), 1u);
  CHECK(var_result[0]);

  switch (var_result[0]->getType()) {
    case QueryDataType::FLOAT: {
      float var = var_result[0]->getVal<float>();
      if (isNullValue(var)) {
        eval_op->results_ = {std::make_shared<AnyDataType>(QueryDataType::FLOAT, var)};
        break;
      }
      float val = 0.0f;
      LOG_IF(WARNING, var < 0.0)
          << "Attempting to calculate a stddev with a variance < 0 for operator "
          << std::string(*parent_xform_op);
      if (var > 0) {
        val = sqrt(var);
      }
      eval_op->results_ = {std::make_shared<AnyDataType>(QueryDataType::FLOAT, val)};
      break;
    }
    case QueryDataType::DOUBLE: {
      double var = var_result[0]->getVal<double>();
      if (isNullValue(var)) {
        eval_op->results_ = {std::make_shared<AnyDataType>(QueryDataType::DOUBLE, var)};
        break;
      }
      double val = 0.0f;
      LOG_IF(WARNING, var < 0.0)
          << "Attempting to calculate a stddev with a variance < 0 for operator "
          << std::string(*parent_xform_op);
      if (var > 0) {
        val = sqrt(var);
      }
      eval_op->results_ = {std::make_shared<AnyDataType>(QueryDataType::DOUBLE, val)};
      break;
    }
    default:
      throw std::runtime_error("Data of type " + to_string(var_result[0]->getType()) +
                               ". Only floats & doubles are currently supported for "
                               "calculating standard deviation.");
  }

  return eval_op;
}

SQLTypeInfo AggStdDevOp::getOutputType() const {
  return getFloatEquivalentType(AggOp::getOutputType());
}

const XformOp::EvalResult AggStdDevOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  try {
    return {true,
            Evaluator::create(this,
                              dependency_results,
                              dep_outputs.at(XformOp::serializeOpType(OpType::kVariance)),
                              is_pop_)};
  } catch (...) {
    LOG_AGG_INFO_AND_THROW(*this);
  }
  return {true, nullptr};
}

/*********************** DISTINCT evaluation **********************/
void AggDistinctOp::validateInputs() const {
  auto const parent_xform = parent_xform_.lock();
  CHECK(parent_xform);
  auto in_data = parent_xform->getInputDataTable();
  CHECK(in_data);
  validate_num_or_dict_encoded_str_input(in_data, inputs_, this);
}

const XformOp::EvalResult AggDistinctOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  return evaluateThrustOperator(this,
                                parent_xform_.lock(),
                                inputs_,
                                getDataMgr(),
                                getRenderContextNonConst(),
                                evaluator_name,
                                mapped_buffers,
                                false);
}

/********************* COUNTDISTINCT evaluation *********************/
OpEvaluatorShPtr AggCountDistinctOp::Evaluator::create(
    const AggCountDistinctOp* parent_xform_op,
    const XformOp::EvaluatedDepOpMap& dependency_results,
    const std::string& distinct_attr) {
  auto eval_op = std::make_shared<Evaluator>(parent_xform_op);

  auto distinct_itr = dependency_results.find(distinct_attr);
  CHECK(distinct_itr != dependency_results.end());

  // NOTE: not checking that varresult are defined
  // because the getResult() call does that
  auto const& distinct_result = distinct_itr->second->getResults();
  CHECK_EQ(distinct_result.size(), 1u);
  CHECK(distinct_result[0]);
  CHECK(distinct_result[0]->isVector());

  eval_op->results_ = {std::make_shared<AnyDataType>(
      QueryDataType::UINT, static_cast<unsigned int>(distinct_result[0]->size()))};
  return eval_op;
}

void AggCountDistinctOp::validateInputs() const {
  auto const parent_xform = parent_xform_.lock();
  CHECK(parent_xform);
  auto in_data = parent_xform->getInputDataTable();
  CHECK(in_data);
  validate_num_or_dict_encoded_str_input(in_data, inputs_, this);
}

const XformOp::EvalResult AggCountDistinctOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  try {
    return {
        true,
        Evaluator::create(this,
                          dependency_results,
                          dep_outputs.at(XformOp::serializeOpType(OpType::kDistinct)))};
  } catch (...) {
    LOG_AGG_INFO_AND_THROW(*this);
  }
  return {true, nullptr};
}

/******************* DISTINCT_HISTOGRAM evaluation ******************/
void AggDistinctHistogramOp::validateInputs() const {
  auto const parent_xform = parent_xform_.lock();
  CHECK(parent_xform);
  auto in_data = parent_xform->getInputDataTable();
  CHECK(in_data);
  validate_num_or_dict_encoded_str_input(in_data, inputs_, this);
}

const XformOp::EvalResult AggDistinctHistogramOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  return evaluateThrustOperator(this,
                                parent_xform_.lock(),
                                inputs_,
                                getDataMgr(),
                                getRenderContextNonConst(),
                                evaluator_name,
                                mapped_buffers,
                                false,
                                props_);
}

void AggDistinctHistogramOp::serializePropsFromJSONObj(std::stringstream& ss,
                                                       const JSONLocation& json_loc) {
  Props props(json_loc);
  props.serialize(ss);
}

/****************** MEDIAN/QUANTILE evaluation ********************/
SQLTypeInfo AggQuantileOp::getOutputType() const {
  // NOTE: median is a floating-pt value to properly handle the case
  // where there is an even number of values to compute the median
  return getFloatEquivalentType(AggOp::getOutputType());
}

const XformOp::EvalResult AggQuantileOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  try {
    CHECK_EQ(dep_outputs_.size(), 1u);
    auto const itr = dep_outputs_.begin();
    return {
        true,
        Evaluator::create(this, getDataMgr(), dependency_results, itr->second, props_)};
  } catch (...) {
    LOG_AGG_INFO_AND_THROW(*this);
  }
  return {true, nullptr};
}

void AggQuantileOp::serializePropsFromJSONObj(std::stringstream& ss,
                                              const JSONLocation& json_loc) {
  Props props(json_loc);
  props.serialize(ss);
}

/******************** TOPK/BOTTOMK evaluation *********************/
void AggTopBottomKOp::validateInputs() const {
  auto const parent_xform = parent_xform_.lock();
  CHECK(parent_xform);
  auto in_data = parent_xform->getInputDataTable();
  CHECK(in_data);
  validate_num_or_dict_encoded_str_input(in_data, inputs_, this);
}

const XformOp::EvalResult AggTopBottomKOp::evaluateOp(
    const std::string& evaluator_name,
    InteropBufferMgr* mapped_buffers,
    const EvaluatedDepOpMap& dependency_results) {
  auto distinct_hist_itr = dependency_results.find(
      dep_outputs.at(XformOp::serializeOpType(OpType::kDistinctHistogram)));
  CHECK(distinct_hist_itr != dependency_results.end());

  CHECK(distinct_hist_itr->second);
  auto const& distinct_results = distinct_hist_itr->second->getResults();
  AggDistinctHistogramOp::Evaluator::validateData(distinct_results);

  return evaluateThrustOperatorFromDepResults(this,
                                              parent_xform_.lock(),
                                              inputs_,
                                              getDataMgr(),
                                              getRenderContextNonConst(),
                                              evaluator_name,
                                              false,
                                              distinct_hist_itr->second,
                                              asc_,
                                              k_);
}

/*********************** Operator Dependency Info ***********************/
namespace {

void validateInputDependency(const XformOp* op, const XformOpShPtr& dep_op) {
  CHECK(dep_op);
  auto dep_info = op->getRequiredDependencyInfo();
  auto const dep_type = XformOp::serializeOperatorProps(*dep_op);
  auto const inputs = dep_op->getInputAttrNames();
  std::for_each(
      inputs.begin(), inputs.end(), [&dep_info, &dep_type](auto const& input_attr) {
        auto itr = dep_info.find(input_attr);
        CHECK(itr != dep_info.end());
        auto dep_itr = itr->second.find(dep_type);
        CHECK(dep_itr != itr->second.end());
      });
}

XformOp::DepOpInfoMap generateInputDependencyInfo(
    const XformOp* op,
    const XformOp::DepOpDefsMap& dep_outputs) {
  XformOp::OpTypeContainer ops;
  for (auto& dep_output : dep_outputs) {
    ops.insert(dep_output.first);
  }
  auto const inputs = op->getInputAttrNames();
  XformOp::DepOpInfoMap rtn;
  for (auto const& input : inputs) {
    rtn.insert({input, ops});
  }
  return rtn;
}

void setInputDependency(XformOp* this_op,
                        const XformOp::DepOpDefsMap& dep_outputs,
                        XformOp::DepOpMap& dependent_ops_map,
                        const XformOpShPtr& dep_op) {
  validateInputDependency(this_op, dep_op);
  auto itr = dep_outputs.find(XformOp::serializeOpType(dep_op->getOpType()));
  RUNTIME_EX_ASSERT(itr != dep_outputs.end(),
                    "The operator " + std::string(*this_op) +
                        " does not accept a dependency operator of type " +
                        to_string(dep_op->getOpType()));
  CHECK(dependent_ops_map.insert({itr->second, dep_op}).second);
}

}  // namespace

/*********************** AVERAGE dependency info ***********************/
XformOp::DepOpDefsMap AggAvgOp::buildDependencyOutputs(const LayoutAttrInfo& input_info) {
  DepOpDefsMap rtn = {{XformOp::serializeOpType(OpType::kCountValid), "cntval"},
                      {XformOp::serializeOpType(OpType::kSum), "sumval"}};
  return rtn;
}

XformOp::DepOpInfoMap AggAvgOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, dep_outputs);
}

void AggAvgOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, dep_outputs, dependent_ops_, op);
}

const XformOp::DepOpMap* AggAvgOp::getDependencyOps(const std::string* op_type) const {
  auto op = OpType::kMaxOpType;
  std::vector<AnyDataType> args;
  if (op_type) {
    std::tie(op, args) = XformOp::deserializeOperatorAndProps(*op_type);
  }
  CHECK_EQ(args.size(), 0u);
  if (!op_type || op == OpType::kCountValid) {
    auto const& output = dep_outputs.at(XformOp::serializeOpType(OpType::kCountValid));
    if (dependent_ops_.find(output) == dependent_ops_.end()) {
      CHECK(dependent_ops_
                .try_emplace(output,
                             std::make_shared<AggValidOp>(
                                 parent_xform_.lock(), getInputInfo(), visited_inputs_))
                .second);
    }
  }

  if (!op_type || op == OpType::kSum) {
    auto const& output = dep_outputs.at(XformOp::serializeOpType(OpType::kSum));
    if (dependent_ops_.find(output) == dependent_ops_.end()) {
      CHECK(dependent_ops_
                .try_emplace(output,
                             std::make_shared<AggSumOp>(
                                 parent_xform_.lock(), getInputInfo(), visited_inputs_))
                .second);
    }
  }

  return &dependent_ops_;
}

/*********************** SQDIFFSUM dependency info ***********************/
const XformOp::DepOpDefsMap AggSqDiffSumOp::dep_outputs = {
    {XformOp::serializeOpType(OpType::kAvg), "avgval"}};

XformOp::DepOpInfoMap AggSqDiffSumOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, dep_outputs);
}

void AggSqDiffSumOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, dep_outputs, dependent_ops_, op);
}

const XformOp::DepOpMap* AggSqDiffSumOp::getDependencyOps(
    const std::string* op_type) const {
  auto op = OpType::kMaxOpType;
  std::vector<AnyDataType> args;
  if (op_type) {
    std::tie(op, args) = XformOp::deserializeOperatorAndProps(*op_type);
  }
  CHECK_EQ(args.size(), 0u);
  if (!op_type || op == OpType::kAvg) {
    auto const& output = dep_outputs.at(XformOp::serializeOpType(OpType::kAvg));
    if (dependent_ops_.find(output) == dependent_ops_.end()) {
      CHECK(dependent_ops_
                .try_emplace(output,
                             std::make_shared<AggAvgOp>(
                                 parent_xform_.lock(), getInputInfo(), visited_inputs_))
                .second);
    }
  }

  return &dependent_ops_;
}

/*********************** VARIANCE dependency info ***********************/
XformOp::DepOpDefsMap AggVarianceOp::buildDependencyOutputs(
    const LayoutAttrInfo& input_info) {
  DepOpDefsMap rtn = {{XformOp::serializeOpType(OpType::kCountValid), "cntval"},
                      {XformOp::serializeOpType(OpType::kSQDiffSum), "sqdiffsumval"}};
  return rtn;
}

XformOp::DepOpInfoMap AggVarianceOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, dep_outputs);
}

void AggVarianceOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, dep_outputs, dependent_ops_, op);
}

const XformOp::DepOpMap* AggVarianceOp::getDependencyOps(
    const std::string* op_type) const {
  auto op = OpType::kMaxOpType;
  std::vector<AnyDataType> args;
  if (op_type) {
    std::tie(op, args) = XformOp::deserializeOperatorAndProps(*op_type);
  }
  CHECK_EQ(args.size(), 0u);
  if (!op_type || op == OpType::kCountValid) {
    auto const& output = dep_outputs.at(XformOp::serializeOpType(OpType::kCountValid));
    if (dependent_ops_.find(output) == dependent_ops_.end()) {
      CHECK(dependent_ops_
                .try_emplace(output,
                             std::make_shared<AggValidOp>(
                                 parent_xform_.lock(), getInputInfo(), visited_inputs_))
                .second);
    }
  }

  if (!op_type || op == OpType::kSQDiffSum) {
    auto const& output = dep_outputs.at(XformOp::serializeOpType(OpType::kSQDiffSum));
    if (dependent_ops_.find(output) == dependent_ops_.end()) {
      CHECK(dependent_ops_
                .try_emplace(output,
                             std::make_shared<AggSqDiffSumOp>(
                                 parent_xform_.lock(), getInputInfo(), visited_inputs_))
                .second);
    }
  }

  return &dependent_ops_;
}

/*********************** STDDEV dependency info ***********************/
const XformOp::DepOpDefsMap AggStdDevOp::dep_outputs = {
    {XformOp::serializeOpType(OpType::kVariance), "varval"}};

XformOp::DepOpInfoMap AggStdDevOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, dep_outputs);
}

void AggStdDevOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, dep_outputs, dependent_ops_, op);
}

const XformOp::DepOpMap* AggStdDevOp::getDependencyOps(const std::string* op_type) const {
  auto op = OpType::kMaxOpType;
  std::vector<AnyDataType> args;
  if (op_type) {
    std::tie(op, args) = XformOp::deserializeOperatorAndProps(*op_type);
  }
  CHECK_EQ(args.size(), 0u);
  if (!op_type || op == OpType::kVariance) {
    auto const& output = dep_outputs.at(XformOp::serializeOpType(OpType::kVariance));
    if (dependent_ops_.find(output) == dependent_ops_.end()) {
      CHECK(dependent_ops_
                .try_emplace(
                    output,
                    std::make_shared<AggVarianceOp>(
                        parent_xform_.lock(), getInputInfo(), visited_inputs_, is_pop_))
                .second);
    }
  }
  return &dependent_ops_;
}

/******************** COUNTDISTINCT dependency info ********************/
const XformOp::DepOpDefsMap AggCountDistinctOp::dep_outputs = {
    {XformOp::serializeOpType(OpType::kDistinct), "distinctval"}};

XformOp::DepOpInfoMap AggCountDistinctOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, dep_outputs);
}

void AggCountDistinctOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, dep_outputs, dependent_ops_, op);
}

const XformOp::DepOpMap* AggCountDistinctOp::getDependencyOps(
    const std::string* op_type) const {
  auto op = OpType::kMaxOpType;
  std::vector<AnyDataType> args;
  if (op_type) {
    std::tie(op, args) = XformOp::deserializeOperatorAndProps(*op_type);
  }
  CHECK_EQ(args.size(), 0u);
  if (!op_type || op == OpType::kDistinct) {
    auto const& output = dep_outputs.at(XformOp::serializeOpType(OpType::kDistinct));
    if (dependent_ops_.find(output) == dependent_ops_.end()) {
      CHECK(dependent_ops_
                .try_emplace(output,
                             std::make_shared<AggDistinctOp>(
                                 parent_xform_.lock(), getInputInfo(), visited_inputs_))
                .second);
    }
  }
  return &dependent_ops_;
}

/******************** MEDIAN/QUANTILE dependency info ******************/
namespace {
inline std::string getDefaultDepName() {
  return "distincthistogramval";
}
std::string serializeDepsFromProps(const AggQuantileOp::Props& props) {
  std::stringstream ss;
  AggDistinctHistogramOp::serializeFromProps(ss, props);
  return ss.str();
}
}  // namespace

AggQuantileOp::AggQuantileOp(const XformShPtr& parent_xform,
                             const LayoutAttrInfo& input_info,
                             const VisitedInputsSetShPtr& visited_inputs,
                             const uint16_t num_quantiles,
                             const bool include_extrema,
                             const bool approximate,
                             const size_t num_bins)
    : AggDepOp(parent_xform, input_info, visited_inputs, true)
    , is_median_{false}
    , props_{num_quantiles, include_extrema, approximate, num_bins}
    , dep_outputs_{{{serializeDepsFromProps(props_), getDefaultDepName()}}} {
  validateInputs();
  validateInputBuffers();
}

AggQuantileOp::AggQuantileOp(const XformShPtr& parent_xform,
                             const LayoutAttrInfo& input_info,
                             const VisitedInputsSetShPtr& visited_inputs,
                             const bool approximate,
                             const size_t num_bins)
    : AggDepOp(parent_xform, input_info, visited_inputs, true)
    , is_median_{true}
    , props_{2, false, approximate, num_bins}
    , dep_outputs_{{{serializeDepsFromProps(props_), getDefaultDepName()}}} {
  validateInputs();
  validateInputBuffers();
}

AggQuantileOp::AggQuantileOp(const XformShPtr& parent_xform,
                             const LayoutAttrInfo& input_info,
                             const VisitedInputsSetShPtr& visited_inputs,
                             const JSONLocation& json_loc)
    : AggQuantileOp(parent_xform,
                    input_info,
                    visited_inputs,
                    Props::getNumQuantilesFromJSONObj(json_loc),
                    Props::getIncludeExtremaFromJSONObj(json_loc),
                    AggDistinctHistogramOp::Props::getApproximateFromJSONObj(json_loc),
                    AggDistinctHistogramOp::Props::getNumBinsFromJSONObj(json_loc)) {}

XformOp::DepOpInfoMap AggQuantileOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, dep_outputs_);
}

void AggQuantileOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, dep_outputs_, dependent_ops_, op);
}

const XformOp::DepOpMap* AggQuantileOp::getDependencyOps(
    const std::string* op_type) const {
  auto op = OpType::kMaxOpType;
  std::vector<AnyDataType> args;
  if (op_type) {
    std::tie(op, args) = XformOp::deserializeOperatorAndProps(*op_type);
    auto const dep_outputs = dep_outputs_;
    CHECK(dep_outputs.find(*op_type) != dep_outputs.end());
    CHECK_EQ(args.size(), 2u);
    CHECK_EQ(props_.approximate, args[0].getVal<bool>());
    CHECK_EQ(props_.num_bins, args[1].getVal<size_t>());
  }
  if (!op_type || op == OpType::kDistinctHistogram) {
    auto const output = getDefaultDepName();
    if (dependent_ops_.find(output) == dependent_ops_.end()) {
      CHECK(
          dependent_ops_
              .try_emplace(output,
                           std::make_shared<AggDistinctHistogramOp>(parent_xform_.lock(),
                                                                    getInputInfo(),
                                                                    visited_inputs_,
                                                                    props_.approximate,
                                                                    props_.num_bins))
              .second);
    }
  }
  return &dependent_ops_;
}

/********************* TOPK/BOTTOMK dependency info ********************/
const XformOp::DepOpDefsMap AggTopBottomKOp::dep_outputs = {
    {XformOp::serializeOpType(OpType::kDistinctHistogram), "distincthistogramval"}};

XformOp::DepOpInfoMap AggTopBottomKOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, dep_outputs);
}

void AggTopBottomKOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, dep_outputs, dependent_ops_, op);
}

const XformOp::DepOpMap* AggTopBottomKOp::getDependencyOps(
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
                    std::make_shared<AggDistinctHistogramOp>(
                        parent_xform_.lock(), getInputInfo(), visited_inputs_, false))
                .second);
    }
  }
  return &dependent_ops_;
}

}  // namespace QueryRenderer
