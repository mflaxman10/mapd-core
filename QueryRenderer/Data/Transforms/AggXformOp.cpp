#include "AggXformOp.h"
#include "BaseXform.h"
#include "Utils.h"

#include <Shared/thread_count.h>
#include <boost/algorithm/string.hpp>

#include <CudaMgr/CudaMgr.h>

#include "QueryRenderer/Data/Utils.h"
#include "QueryRenderer/QueryDataLayout.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Utils/TypeUtils.h"

#ifdef HAVE_CUDA
#include "DataMgr/Allocators/ThrustAllocator.h"
#include "DataMgr/DataMgr.h"
#include "QueryRenderer/Utils/CudaUtils.h"
#endif  // HAVE_CUDA

using ::GfxDriver::BufferAttrType;

namespace QueryRenderer {

using ::GfxDriver::BufferLayoutShPtr;
using ::GfxDriver::BufferLayoutType;

namespace {

void validateDataLayoutForThrust(const AggOp* currOp,
                                 const std::string& attr,
                                 const ::GfxDriver::BufferLayoutShPtr& dataLayout) {
  CHECK(currOp && dataLayout && dataLayout->hasAttribute(attr));

  switch (dataLayout->getLayoutType()) {
    case BufferLayoutType::kInterleaved: {
      auto& attrinfo = dataLayout->getAttributeInfo(attr);
      auto stride = static_cast<int>(dataLayout->getNumBytesPerItem());
      auto bytesz = attrinfo.type_info->numBytes();

      if (attrinfo.offset % bytesz != 0) {
        throw std::runtime_error(
            "An invalid alignment of the data buffer containing the attribute \"" + attr +
            "\" exists. The attribute's GL type is: " + attrinfo.type_info->declString() +
            " which has a byte size of " + std::to_string(bytesz) +
            " which does not align with its offset " + std::to_string(attrinfo.offset) +
            " in the buffer. The offset must be divisible by the attribute's byte size.");
      }

      if (stride % bytesz != 0) {
        throw std::runtime_error(
            "An invalid alignment of the data buffer containing the attribute \"" + attr +
            "\" exists. The attribute's GL type is: " + attrinfo.type_info->declString() +
            " which has a byte size of " + std::to_string(bytesz) +
            " which does not align with the stride: " + std::to_string(stride) +
            ". The stride must be divisible by the attribute's byte size.");
      }

      // NOTE: attrs in interleaved layouts are always retrieved in offset ascending order
      // when retrieved by ascending index
      int startoffset = 0;
      for (int i = 0; i < dataLayout->numAttributes(); ++i) {
        auto info = (*dataLayout)[i];
        auto numbytes = info.type_info->numBytes();
        auto bytediff = info.offset + info.type_info->numComponentBytes() - startoffset;
        if (bytediff > bytesz) {
          if (bytediff % bytesz != 0) {
            throw std::runtime_error(
                "An invalid alignment of the data buffer containing the attribute \"" +
                attr + "\" exists. The attribute's GL type is: " +
                attrinfo.type_info->declString() + " which has a byte size of " +
                std::to_string(bytesz) + " but it does not align with the attribute \"" +
                info.name + "\" which has an offset of " + std::to_string(info.offset) +
                " and a component byte size of " +
                std::to_string(info.type_info->numComponentBytes()) +
                " in the buffer. The offset must be divisible by the attribute's byte "
                "size.");
          }
        } else if (bytediff < bytesz) {
          CHECK_EQ((bytesz < numbytes ? numbytes % bytesz : bytesz % numbytes), 0u)
              << "Invalid layout: " << attrinfo.name << ": "
              << attrinfo.type_info->declString() << ", " << info.name << ": "
              << info.type_info->declString();
        }

        startoffset += ((info.offset + numbytes - startoffset) / bytesz) * bytesz;
      }

      if (startoffset != stride) {
        std::vector<std::string> attrs;
        for (int i = 0; i < dataLayout->numAttributes(); ++i) {
          auto info = (*dataLayout)[i];
          attrs.push_back(info.name);
        }
        CHECK(false) << "Invalid layout: " << attrinfo.name << ": "
                     << attrinfo.type_info->declString() << ", "
                     << ::boost::algorithm::join(attrs, ", ");
      }
      break;
    }
    case BufferLayoutType::kSequential:
    case BufferLayoutType::kCustom:
      throw std::runtime_error("Data layouts of type " +
                               to_string(dataLayout->getLayoutType()) +
                               " are not currently supported for aggregation operators.");
      break;
  }
}

void validateNumOrDictEncodedStrInput(const QueryDataTableShPtr& inDataPtr,
                                      const LayoutAttrInfoSet& inputs,
                                      const AggOp* currop) {
  auto dataPtr = std::dynamic_pointer_cast<BaseQueryDataTableSQLJSON>(inDataPtr);
  if (dataPtr) {
    for (const auto& inputinfo : inputs) {
      auto querydatalayout = getDataLayoutForAttribute(inDataPtr, inputinfo.attr_name);
      CHECK(querydatalayout);
      const auto& typeinfo = querydatalayout->getAttrSQLTypeInfoRef(inputinfo.attr_name);
      RUNTIME_EX_ASSERT(
          typeinfo.is_number() ||
              (typeinfo.is_string() && typeinfo.get_compression() == kENCODING_DICT),
          "Input \"" + inputinfo.attr_name + "\" is of type " + typeinfo.get_type_name() +
              ". Only numeric types and dict-encoded strings are currently supported as "
              "inputs for "
              "aggregate transform operator " +
              to_string(currop->getOpType()) + ".");
    }
  } else {
    XformOp::validateNumericGLType(inDataPtr, inputs, currop);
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
               << GfxDriver::RenderError::formatFileLineString(file,
                                                               std::to_string(lineno));
  }
  std::rethrow_exception(eptr);
}

#define LOG_AGG_INFO_AND_THROW(op) \
  log_agg_info_and_throw(op, __FILE__, __LINE__, std::current_exception());

#ifdef HAVE_CUDA
template <typename AggOpClass, typename... Targs>
const XformOp::EvalResult evaluateThrustOperatorFromDepResults(
    AggOpClass* agg_op,
    const XformShPtr& prnt_xform,
    const LayoutAttrInfoSet& inputs,
    Data_Namespace::DataMgr& data_mgr,
    QueryRendererContext& ctx,
    const std::string& evaluator_name,
    const bool must_have_data,
    const OpEvaluatorShPtr& dep_op,
    Targs&&... Fargs) {
  CHECK(prnt_xform);
  CHECK_EQ(inputs.size(), 1u);
  const auto inputitr = inputs.begin();
  OpEvaluatorShPtr op_eval;
  bool eval_finished = true;

  try {
    std::string serialized_op_str;
    const auto is_distrib_render = ctx.isLeafRender() || ctx.isAggregatorRender();
    if (is_distrib_render &&
        ctx.hasAggData(evaluator_name,
                       prnt_xform->getSourceDataTableName(),
                       inputitr->attr_name,
                       (serialized_op_str = XformOp::serializeOperatorProps(agg_op)),
                       QueryRendererContext::DistribDataAggMode::kPostAggregation)) {
      const auto& data =
          ctx.getAggData(evaluator_name,
                         prnt_xform->getSourceDataTableName(),
                         inputitr->attr_name,
                         serialized_op_str,
                         QueryRendererContext::DistribDataAggMode::kPostAggregation);
      op_eval = thrust::ThrustOpEvaluator::createEvaluatorFromData(agg_op, data);
    } else {
      CHECK(dep_op);
      const auto& results = dep_op->getResults();
      if (results.size()) {
        auto& cudaCtxVector = data_mgr.getCudaMgr()->getDeviceContexts();
        // TODO(croot): have a better metric for which gpu to use here
        // Use the one with less gpu memory?
        // Defaulting to the first for now.
        CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cudaCtxVector[0]), 0);
        op_eval = thrust::ThrustDepResultOpEvaluator::createEvaluator(
            agg_op,
            dep_op,
            std::make_unique<DataMgrThrustContext>(ThrustAllocator(&data_mgr, 0)),
            Fargs...);

        if (is_distrib_render) {
          ctx.setAggData(evaluator_name,
                         prnt_xform->getSourceDataTableName(),
                         inputitr->attr_name,
                         serialized_op_str,
                         op_eval->getResults(),
                         ctx.isAggregatorRender()
                             ? QueryRendererContext::DistribDataAggMode::kPostAggregation
                             : QueryRendererContext::DistribDataAggMode::kPreAggregation);
          eval_finished = ctx.isAggregatorRender();
        }
      } else if (!must_have_data) {
        op_eval = thrust::ThrustOpEvaluator::createEmptyEvaluator(agg_op, *inputitr);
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
                                                 const XformShPtr& prnt_xform,
                                                 const LayoutAttrInfoSet& inputs,
                                                 Data_Namespace::DataMgr& data_mgr,
                                                 QueryRendererContext& ctx,
                                                 const std::string& evaluator_name,
                                                 InteropBufferMgr* mapped_buffers,
                                                 const bool must_have_data,
                                                 Targs&&... Fargs) {
  CHECK(prnt_xform);
  CHECK_EQ(inputs.size(), 1u);
  const auto inputitr = inputs.begin();
  OpEvaluatorShPtr op_eval;
  bool eval_finished = true;
  const auto is_distrib_render = ctx.isLeafRender() || ctx.isAggregatorRender();

  try {
    std::string serialized_op_str;
    if (is_distrib_render &&
        ctx.hasAggData(evaluator_name,
                       prnt_xform->getSourceDataTableName(),
                       inputitr->attr_name,
                       (serialized_op_str = XformOp::serializeOperatorProps(agg_op)),
                       QueryRendererContext::DistribDataAggMode::kPostAggregation)) {
      const auto& data =
          ctx.getAggData(evaluator_name,
                         prnt_xform->getSourceDataTableName(),
                         inputitr->attr_name,
                         serialized_op_str,
                         QueryRendererContext::DistribDataAggMode::kPostAggregation);
      op_eval = thrust::ThrustOpEvaluator::createEvaluatorFromData(agg_op, data);
    } else {
      auto bufferInfo = mapped_buffers->getThrustBuffersForAttrs(
          prnt_xform->getInputDataTable(), inputs);
      if (bufferInfo.size()) {
        CHECK_EQ(bufferInfo.size(), 1u);
        auto itr = bufferInfo.begin();
        if (itr->buffer_data_map.size()) {
          auto createfunc =
              std::bind(thrust::ThrustOpEvaluator::createEvaluator<AggOpClass, Targs...>,
                        agg_op,
                        std::placeholders::_1,
                        std::placeholders::_2,
                        std::placeholders::_3,
                        *itr,
                        std::placeholders::_4,
                        std::placeholders::_5,
                        std::forward<Targs>(Fargs)...);
          auto& cudaCtxVector = data_mgr.getCudaMgr()->getDeviceContexts();
          auto dowork = [&data_mgr, &cudaCtxVector, &createfunc](const auto& gpuitem) {
            CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cudaCtxVector[gpuitem.first]),
                                     gpuitem.first);
            return createfunc(std::make_unique<DataMgrThrustContext>(
                                  ThrustAllocator(&data_mgr, gpuitem.first)),
                              gpuitem.second.thrust_data_ptr,
                              gpuitem.second.num_bytes,
                              gpuitem.second.layout_buffer,
                              gpuitem.second.invalid_key);
          };
          if (itr->buffer_data_map.size() > 1) {
            std::vector<std::future<OpEvaluatorShPtr>> perGpuThreads;
            for (auto& item : itr->buffer_data_map) {
              perGpuThreads.push_back(std::async(std::launch::async, dowork, item));
            }

            std::vector<OpEvaluatorShPtr> threadEvaluators;
            for (auto& perGpuThread : perGpuThreads) {
              threadEvaluators.push_back(perGpuThread.get());
            }
            op_eval = AggOpClass::Evaluator::mergeEvaluators(threadEvaluators);
          } else {
            op_eval = dowork(*(itr->buffer_data_map.begin()));
          }
        } else if (!must_have_data) {
          op_eval = thrust::ThrustOpEvaluator::createEmptyEvaluator(agg_op, *itr);
        } else {
          throw OpEmptyDataError("There is no data for operator " +
                                 to_string(agg_op->getOpType()) + ".");
        }

        if (is_distrib_render) {
          ctx.setAggData(evaluator_name,
                         prnt_xform->getSourceDataTableName(),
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
          ctx.setAggData(evaluator_name,
                         prnt_xform->getSourceDataTableName(),
                         inputitr->attr_name,
                         serialized_op_str,
                         thrust::ThrustOpEvaluator::createNullEvaluator(agg_op, *inputitr)
                             ->getResults(),
                         QueryRendererContext::DistribDataAggMode::kPreAggregation);
        } else if (!must_have_data) {
          op_eval = thrust::ThrustOpEvaluator::createEmptyEvaluator(agg_op, *inputitr);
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
#endif  // HAVE_CUDA

}  // namespace

SQLTypeInfo AggOp::getOutputType() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  CHECK_EQ(_inputs.size(), 1u);
  const auto itr = _inputs.begin();
  auto layout = getDataLayoutForAttribute(inDataPtr, itr->attr_name);
  if (layout) {
    return layout->getAttrSQLTypeInfoRef(itr->attr_name);
  }
  return QueryDataLayout::render_type_to_sql_type(
      inDataPtr->getAttributeGLType(itr->attr_name));
}

BufferAttrType AggOp::getOutputBufferAttrType() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  CHECK_EQ(_inputs.size(), 1u);

  const auto itr = _inputs.begin();
  if (!inDataPtr->hasAttribute(itr->attr_name)) {
    const auto& ctx = getRenderContext();
    CHECK(ctx.isAggregatorRender() || ctx.isLeafRender());
    auto layout = getDataLayoutForAttribute(inDataPtr, itr->attr_name);
    CHECK(layout) << "attr: \"" << itr->attr_name << "\", op: " << to_string(getOpType());
    return layout->getBufferLayout()->getAttributeType(itr->attr_name);
  }
  return inDataPtr->getAttributeGLType(itr->attr_name);
}

void AggOp::_validateInputBuffers() {
  if (!_visitedInputs) {
    _visitedInputs = std::make_shared<std::unordered_set<std::string>>();
  }
  for (auto& input : _inputs) {
    if (_visitedInputs->find(input.attr_name) == _visitedInputs->end()) {
      validateDataLayoutForThrust(this, input.attr_name, input.buffer_layout);
      _visitedInputs->insert(input.attr_name);
    }
  }
}

/*********************** COUNT evaluation ***********************/
void AggCountOp::_validateInputs() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  validateNumOrDictEncodedStrInput(inDataPtr, _inputs, this);
}

const XformOp::EvalResult AggCountOp::_evaluate(
    const std::string& evaluatorName,
    InteropBufferMgr* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  return evaluateThrustOperator(this,
                                _prntXform.lock(),
                                _inputs,
                                getDataMgr(),
                                getRenderContextNonConst(),
                                evaluatorName,
                                mappedBuffers,
                                false);
#else
  CHECK(false) << "Not implemented yet";
#endif  // HAVE_CUDA
  return {true, nullptr};
}

/*********************** VALID evaluation ***********************/
void AggValidOp::_validateInputs() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  validateNumOrDictEncodedStrInput(inDataPtr, _inputs, this);
}

const XformOp::EvalResult AggValidOp::_evaluate(
    const std::string& evaluatorName,
    InteropBufferMgr* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  return evaluateThrustOperator(this,
                                _prntXform.lock(),
                                _inputs,
                                getDataMgr(),
                                getRenderContextNonConst(),
                                evaluatorName,
                                mappedBuffers,
                                false);
#else
  CHECK(false) << "Not implemented yet";
#endif  // HAVE_CUDA
  return {true, nullptr};
}

/*********************** MISSING evaluation ***********************/
void AggMissingOp::_validateInputs() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  validateNumOrDictEncodedStrInput(inDataPtr, _inputs, this);
}

const XformOp::EvalResult AggMissingOp::_evaluate(
    const std::string& evaluatorName,
    InteropBufferMgr* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  return evaluateThrustOperator(this,
                                _prntXform.lock(),
                                _inputs,
                                getDataMgr(),
                                getRenderContextNonConst(),
                                evaluatorName,
                                mappedBuffers,
                                false);
#else
  CHECK(false) << "Not implemented yet";
#endif  // HAVE_CUDA
  return {true, nullptr};
}

/*********************** MIN evaluation ***********************/
const XformOp::EvalResult AggMinOp::_evaluate(
    const std::string& evaluatorName,
    InteropBufferMgr* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  return evaluateThrustOperator(this,
                                _prntXform.lock(),
                                _inputs,
                                getDataMgr(),
                                getRenderContextNonConst(),
                                evaluatorName,
                                mappedBuffers,
                                true);
#else
  CHECK(false) << "Not implemented yet";
#endif  // HAVE_CUDA
  return {true, nullptr};
}

/*********************** MAX evaluation ***********************/
const XformOp::EvalResult AggMaxOp::_evaluate(
    const std::string& evaluatorName,
    InteropBufferMgr* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  return evaluateThrustOperator(this,
                                _prntXform.lock(),
                                _inputs,
                                getDataMgr(),
                                getRenderContextNonConst(),
                                evaluatorName,
                                mappedBuffers,
                                true);
#else
  CHECK(false) << "Not implemented yet";
#endif  // HAVE_CUDA
  return {true, nullptr};
}

/*********************** SUM evaluation ***********************/
const XformOp::EvalResult AggSumOp::_evaluate(
    const std::string& evaluatorName,
    InteropBufferMgr* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  return evaluateThrustOperator(this,
                                _prntXform.lock(),
                                _inputs,
                                getDataMgr(),
                                getRenderContextNonConst(),
                                evaluatorName,
                                mappedBuffers,
                                false);
#else
  CHECK(false) << "Not implemented yet";
#endif  // HAVE_CUDA
  return {true, nullptr};
}

/*********************** AVG evaluation ***********************/
OpEvaluatorShPtr AggAvgOp::Evaluator::create(
    const AggAvgOp* prnt_xform_op,
    const XformOp::EvaluatedDepOpMap& dependencyResults,
    const std::string& countattr,
    const std::string& sumattr) {
  std::shared_ptr<Evaluator> op(new Evaluator(prnt_xform_op));

  auto cntitr = dependencyResults.find(countattr);
  auto sumitr = dependencyResults.find(sumattr);
  CHECK(cntitr != dependencyResults.end());
  CHECK(sumitr != dependencyResults.end());

  // NOTE: not checking that cntresult/sumresult are defined
  // because the getResult() call does that
  const auto& cntresult = cntitr->second->getResults();
  const auto& sumresult = sumitr->second->getResults();
  CHECK_EQ(cntresult.size(), sumresult.size());
  CHECK_EQ(cntresult.size(), 1u);
  CHECK(cntresult[0]);
  CHECK(sumresult[0]);

  switch (sumresult[0]->getType()) {
    case QueryDataType::INT:
    case QueryDataType::UINT:
    case QueryDataType::FLOAT: {
      auto denom = cntresult[0]->getVal<float>();
      CHECK_NE(denom, getNullValue<float>());
      if (!denom) {
        op->results_ = {
            std::make_shared<AnyDataType>(QueryDataType::FLOAT, getNullValue<float>())};
      } else {
        op->results_ = {std::make_shared<AnyDataType>(
            QueryDataType::FLOAT, sumresult[0]->getVal<float>() / denom)};
      }
      break;
    }
    case QueryDataType::INT64:
    case QueryDataType::UINT64:
    case QueryDataType::DOUBLE: {
      auto denom = cntresult[0]->getVal<double>();
      CHECK_NE(denom, getNullValue<double>());
      if (!denom) {
        op->results_ = {
            std::make_shared<AnyDataType>(QueryDataType::DOUBLE, getNullValue<double>())};
      } else {
        op->results_ = {std::make_shared<AnyDataType>(
            QueryDataType::DOUBLE, sumresult[0]->getVal<double>() / denom)};
      }
      break;
    }
    default:
      throw std::runtime_error(
          "Data of type " + to_string(sumresult[0]->getType()) +
          ". Only single-value types are currently supported for calculating averages.");
  }

  return op;
}

SQLTypeInfo AggAvgOp::getOutputType() const {
  return getFltEquivType(AggOp::getOutputType());
}

const XformOp::EvalResult AggAvgOp::_evaluate(
    const std::string& evaluatorName,
    InteropBufferMgr* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
  try {
    return {
        true,
        Evaluator::create(this,
                          dependencyResults,
                          depoutputs.at(XformOp::serializeOpType(OpType::COUNT_VALID)),
                          depoutputs.at(XformOp::serializeOpType(OpType::SUM)))};
  } catch (...) {
    LOG_AGG_INFO_AND_THROW(*this);
  }
  return {true, nullptr};
}

/**************** SQDIFFSUM evaluation (variance dependency only) ******************/
SQLTypeInfo AggSqDiffSumOp::getOutputType() const {
  return getFltEquivType(AggOp::getOutputType());
}

const XformOp::EvalResult AggSqDiffSumOp::_evaluate(
    const std::string& evaluatorName,
    InteropBufferMgr* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  auto avgitr =
      dependencyResults.find(depoutputs.at(XformOp::serializeOpType(OpType::AVG)));
  CHECK(avgitr != dependencyResults.end());
  CHECK(avgitr->second);
  return evaluateThrustOperator(this,
                                _prntXform.lock(),
                                _inputs,
                                getDataMgr(),
                                getRenderContextNonConst(),
                                evaluatorName,
                                mappedBuffers,
                                false,
                                avgitr->second);
#else
  CHECK(false) << "Not implemented yet";
#endif  // HAVE_CUDA
  return {true, nullptr};
}

/****************** VARIANCE/VARIANCEP evaluation ******************/
OpEvaluatorShPtr AggVarianceOp::Evaluator::create(
    const AggVarianceOp* prnt_xform_op,
    const XformOp::EvaluatedDepOpMap& dependencyResults,
    const std::string& countattr,
    const std::string& sqdiffsumattr,
    // if true, calculate population variance, otherwise sample variance
    const bool is_pop) {
  std::shared_ptr<Evaluator> op(new Evaluator(prnt_xform_op, is_pop));

  auto cntitr = dependencyResults.find(countattr);
  auto sumitr = dependencyResults.find(sqdiffsumattr);
  CHECK(cntitr != dependencyResults.end());
  CHECK(sumitr != dependencyResults.end());

  // NOTE: not checking that cntresult/sumresult are defined
  // because the getResult() call does that
  const auto& cntresult = cntitr->second->getResults();
  const auto& sumresult = sumitr->second->getResults();
  CHECK_EQ(cntresult.size(), sumresult.size());
  CHECK_EQ(cntresult.size(), 1u);
  CHECK(cntresult[0]);
  CHECK(sumresult[0]);

  switch (sumresult[0]->getType()) {
    case QueryDataType::INT:
    case QueryDataType::UINT:
    case QueryDataType::FLOAT: {
      auto denom = cntresult[0]->getVal<float>();
      auto numerator = sumresult[0]->getVal<float>();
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
      auto denom = cntresult[0]->getVal<double>();
      auto numerator = sumresult[0]->getVal<double>();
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
          "Data of type " + to_string(sumresult[0]->getType()) +
          ". Only floats & doubles are currently supported for calculating variance.");
  }

  return op;
}

SQLTypeInfo AggVarianceOp::getOutputType() const {
  return getFltEquivType(AggOp::getOutputType());
}

const XformOp::EvalResult AggVarianceOp::_evaluate(
    const std::string& evaluatorName,
    InteropBufferMgr* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
  try {
    return {
        true,
        Evaluator::create(this,
                          dependencyResults,
                          depoutputs.at(XformOp::serializeOpType(OpType::COUNT_VALID)),
                          depoutputs.at(XformOp::serializeOpType(OpType::SQDIFFSUM)),
                          is_pop_)};
  } catch (...) {
    LOG_AGG_INFO_AND_THROW(*this);
  }
  return {true, nullptr};
}

/*********************** STDDEV evaluation ***********************/
OpEvaluatorShPtr AggStdDevOp::Evaluator::create(
    const AggStdDevOp* prnt_xform_op,
    const XformOp::EvaluatedDepOpMap& dependencyResults,
    const std::string& varianceattr,
    const bool is_pop) {
  std::shared_ptr<Evaluator> evalop(new Evaluator(prnt_xform_op, is_pop));

  auto varianceitr = dependencyResults.find(varianceattr);
  CHECK(varianceitr != dependencyResults.end());

  // NOTE: not checking that varresult are defined
  // because the getResult() call does that
  CHECK(varianceitr->second->getOpType() == AggVarianceOp::operatorType(is_pop));
  const auto& varresult = varianceitr->second->getResults();
  CHECK_EQ(varresult.size(), 1u);
  CHECK(varresult[0]);

  switch (varresult[0]->getType()) {
    case QueryDataType::FLOAT: {
      float var = varresult[0]->getVal<float>();
      if (isNullValue(var)) {
        evalop->results_ = {std::make_shared<AnyDataType>(QueryDataType::FLOAT, var)};
        break;
      }
      float val = 0.0f;
      LOG_IF(WARNING, var < 0.0)
          << "Attempting to calculate a stddev with a variance < 0 for operator "
          << std::string(*prnt_xform_op);
      if (var > 0) {
        val = sqrt(var);
      }
      evalop->results_ = {std::make_shared<AnyDataType>(QueryDataType::FLOAT, val)};
      break;
    }
    case QueryDataType::DOUBLE: {
      double var = varresult[0]->getVal<double>();
      if (isNullValue(var)) {
        evalop->results_ = {std::make_shared<AnyDataType>(QueryDataType::DOUBLE, var)};
        break;
      }
      double val = 0.0f;
      LOG_IF(WARNING, var < 0.0)
          << "Attempting to calculate a stddev with a variance < 0 for operator "
          << std::string(*prnt_xform_op);
      if (var > 0) {
        val = sqrt(var);
      }
      evalop->results_ = {std::make_shared<AnyDataType>(QueryDataType::DOUBLE, val)};
      break;
    }
    default:
      throw std::runtime_error("Data of type " + to_string(varresult[0]->getType()) +
                               ". Only floats & doubles are currently supported for "
                               "calculating standard deviation.");
  }

  return evalop;
}

SQLTypeInfo AggStdDevOp::getOutputType() const {
  return getFltEquivType(AggOp::getOutputType());
}

const XformOp::EvalResult AggStdDevOp::_evaluate(
    const std::string& evaluatorName,
    InteropBufferMgr* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
  try {
    return {true,
            Evaluator::create(this,
                              dependencyResults,
                              depoutputs.at(XformOp::serializeOpType(OpType::VARIANCE)),
                              is_pop_)};
  } catch (...) {
    LOG_AGG_INFO_AND_THROW(*this);
  }
  return {true, nullptr};
}

/*********************** DISTINCT evaluation **********************/
void AggDistinctOp::_validateInputs() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  validateNumOrDictEncodedStrInput(inDataPtr, _inputs, this);
}

const XformOp::EvalResult AggDistinctOp::_evaluate(
    const std::string& evaluatorName,
    InteropBufferMgr* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  return evaluateThrustOperator(this,
                                _prntXform.lock(),
                                _inputs,
                                getDataMgr(),
                                getRenderContextNonConst(),
                                evaluatorName,
                                mappedBuffers,
                                false);
#else
  CHECK(false) << "Not implemented yet";
#endif  // HAVE_CUDA
  return {true, nullptr};
}

/********************* COUNTDISTINCT evaluation *********************/
OpEvaluatorShPtr AggCountDistinctOp::Evaluator::create(
    const AggCountDistinctOp* prnt_xform_op,
    const XformOp::EvaluatedDepOpMap& dependencyResults,
    const std::string& distinctattr) {
  std::shared_ptr<Evaluator> evalop(new Evaluator(prnt_xform_op));

  auto distinctitr = dependencyResults.find(distinctattr);
  CHECK(distinctitr != dependencyResults.end());

  // NOTE: not checking that varresult are defined
  // because the getResult() call does that
  const auto& distinctresult = distinctitr->second->getResults();
  CHECK_EQ(distinctresult.size(), 1u);
  CHECK(distinctresult[0]);
  CHECK(distinctresult[0]->isVector());

  evalop->results_ = {std::make_shared<AnyDataType>(
      QueryDataType::UINT, static_cast<unsigned int>(distinctresult[0]->size()))};
  return evalop;
}

void AggCountDistinctOp::_validateInputs() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  validateNumOrDictEncodedStrInput(inDataPtr, _inputs, this);
}

const XformOp::EvalResult AggCountDistinctOp::_evaluate(
    const std::string& evaluatorName,
    InteropBufferMgr* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
  try {
    return {true,
            Evaluator::create(this,
                              dependencyResults,
                              depoutputs.at(XformOp::serializeOpType(OpType::DISTINCT)))};
  } catch (...) {
    LOG_AGG_INFO_AND_THROW(*this);
  }
  return {true, nullptr};
}

/******************* DISTINCT_HISTOGRAM evaluation ******************/
void AggDistinctHistogramOp::_validateInputs() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  validateNumOrDictEncodedStrInput(inDataPtr, _inputs, this);
}

const XformOp::EvalResult AggDistinctHistogramOp::_evaluate(
    const std::string& evaluatorName,
    InteropBufferMgr* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  return evaluateThrustOperator(this,
                                _prntXform.lock(),
                                _inputs,
                                getDataMgr(),
                                getRenderContextNonConst(),
                                evaluatorName,
                                mappedBuffers,
                                false,
                                props_);
#else
  CHECK(false) << "Not implemented yet";
#endif  // HAVE_CUDA
  return {true, nullptr};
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
  return getFltEquivType(AggOp::getOutputType());
}

const XformOp::EvalResult AggQuantileOp::_evaluate(
    const std::string& evaluatorName,
    InteropBufferMgr* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
  try {
    CHECK_EQ(depoutputs_.size(), 1u);
    const auto itr = depoutputs_.begin();
    return {
        true,
        Evaluator::create(this, getDataMgr(), dependencyResults, itr->second, props_)};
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
void AggTopBottomKOp::_validateInputs() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  validateNumOrDictEncodedStrInput(inDataPtr, _inputs, this);
}

const XformOp::EvalResult AggTopBottomKOp::_evaluate(
    const std::string& evaluatorName,
    InteropBufferMgr* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  auto distinct_hist_itr = dependencyResults.find(
      depoutputs.at(XformOp::serializeOpType(OpType::DISTINCT_HISTOGRAM)));
  CHECK(distinct_hist_itr != dependencyResults.end());

  CHECK(distinct_hist_itr->second);
  const auto& distinct_results = distinct_hist_itr->second->getResults();
  AggDistinctHistogramOp::Evaluator::validateData(distinct_results);

  return evaluateThrustOperatorFromDepResults(this,
                                              _prntXform.lock(),
                                              _inputs,
                                              getDataMgr(),
                                              getRenderContextNonConst(),
                                              evaluatorName,
                                              false,
                                              distinct_hist_itr->second,
                                              asc_,
                                              k_);
#else
  CHECK(false) << "Not implemented yet";
#endif  // HAVE_CUDA
  return {true, nullptr};
}

/*********************** Operator Dependency Info ***********************/
namespace {

void validateInputDependency(const XformOp* op, const XformOpShPtr& depop) {
  CHECK(depop);
  auto depinfo = op->getRequiredDependencyInfo();
  const auto deptype = XformOp::serializeOperatorProps(*depop);
  const auto inputs = depop->getInputAttrNames();
  std::for_each(
      inputs.begin(), inputs.end(), [&depinfo, &deptype](const auto& inputAttr) {
        auto itr = depinfo.find(inputAttr);
        CHECK(itr != depinfo.end());
        auto depitr = itr->second.find(deptype);
        CHECK(depitr != itr->second.end());
      });
}

XformOp::DepOpInfoMap generateInputDependencyInfo(
    const XformOp* op,
    const XformOp::DepOpDefsMap& depoutputs) {
  XformOp::OpTypeContainer ops;
  for (auto& depoutput : depoutputs) {
    ops.insert(depoutput.first);
  }
  const auto inputs = op->getInputAttrNames();
  XformOp::DepOpInfoMap rtn;
  for (const auto& input : inputs) {
    rtn.insert({input, ops});
  }
  return rtn;
}

void setInputDependency(XformOp* thisop,
                        const XformOp::DepOpDefsMap& depoutputs,
                        XformOp::DepOpMap& dependentOpsMap,
                        const XformOpShPtr& depop) {
  validateInputDependency(thisop, depop);
  auto itr = depoutputs.find(XformOp::serializeOpType(depop->getOpType()));
  RUNTIME_EX_ASSERT(itr != depoutputs.end(),
                    "The operator " + std::string(*thisop) +
                        " does not accept a dependency operator of type " +
                        to_string(depop->getOpType()));
  CHECK(dependentOpsMap.insert({itr->second, depop}).second);
}

}  // namespace

/*********************** AVERAGE dependency info ***********************/
XformOp::DepOpDefsMap AggAvgOp::buildDependencyOutputs(const LayoutAttrInfo& inputInfo) {
  DepOpDefsMap rtn = {{XformOp::serializeOpType(OpType::COUNT_VALID), "cntval"},
                      {XformOp::serializeOpType(OpType::SUM), "sumval"}};
  return rtn;
}

XformOp::DepOpInfoMap AggAvgOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, depoutputs);
}

void AggAvgOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, depoutputs, _dependentOps, op);
}

const XformOp::DepOpMap* AggAvgOp::_getDependencyOps(const std::string* opType) const {
  auto op = OpType::MAX_OP_TYPE;
  std::vector<AnyDataType> args;
  if (opType) {
    std::tie(op, args) = XformOp::deserializeOperatorAndProps(*opType);
  }
  CHECK_EQ(args.size(), 0u);
  if (!opType || op == OpType::COUNT_VALID) {
    auto output = depoutputs.at(XformOp::serializeOpType(OpType::COUNT_VALID));
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(std::piecewise_construct,
                            std::forward_as_tuple(output),
                            std::forward_as_tuple(new AggValidOp(
                                _prntXform.lock(), getInputInfo(), _visitedInputs)));
    }
  }

  if (!opType || op == OpType::SUM) {
    auto output = depoutputs.at(XformOp::serializeOpType(OpType::SUM));
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(std::piecewise_construct,
                            std::forward_as_tuple(output),
                            std::forward_as_tuple(new AggSumOp(
                                _prntXform.lock(), getInputInfo(), _visitedInputs)));
    }
  }

  return &_dependentOps;
}

/*********************** SQDIFFSUM dependency info ***********************/
const XformOp::DepOpDefsMap AggSqDiffSumOp::depoutputs = {
    {XformOp::serializeOpType(OpType::AVG), "avgval"}};

XformOp::DepOpInfoMap AggSqDiffSumOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, depoutputs);
}

void AggSqDiffSumOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, depoutputs, _dependentOps, op);
}

const XformOp::DepOpMap* AggSqDiffSumOp::_getDependencyOps(
    const std::string* opType) const {
  auto op = OpType::MAX_OP_TYPE;
  std::vector<AnyDataType> args;
  if (opType) {
    std::tie(op, args) = XformOp::deserializeOperatorAndProps(*opType);
  }
  CHECK_EQ(args.size(), 0u);
  if (!opType || op == OpType::AVG) {
    auto output = depoutputs.at(XformOp::serializeOpType(OpType::AVG));
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(std::piecewise_construct,
                            std::forward_as_tuple(output),
                            std::forward_as_tuple(new AggAvgOp(
                                _prntXform.lock(), getInputInfo(), _visitedInputs)));
    }
  }

  return &_dependentOps;
}

/*********************** VARIANCE dependency info ***********************/
XformOp::DepOpDefsMap AggVarianceOp::buildDependencyOutputs(
    const LayoutAttrInfo& inputInfo) {
  DepOpDefsMap rtn = {{XformOp::serializeOpType(OpType::COUNT_VALID), "cntval"},
                      {XformOp::serializeOpType(OpType::SQDIFFSUM), "sqdiffsumval"}};
  return rtn;
}

XformOp::DepOpInfoMap AggVarianceOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, depoutputs);
}

void AggVarianceOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, depoutputs, _dependentOps, op);
}

const XformOp::DepOpMap* AggVarianceOp::_getDependencyOps(
    const std::string* opType) const {
  auto op = OpType::MAX_OP_TYPE;
  std::vector<AnyDataType> args;
  if (opType) {
    std::tie(op, args) = XformOp::deserializeOperatorAndProps(*opType);
  }
  CHECK_EQ(args.size(), 0u);
  if (!opType || op == OpType::COUNT_VALID) {
    const auto& output = depoutputs.at(XformOp::serializeOpType(OpType::COUNT_VALID));
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(std::piecewise_construct,
                            std::forward_as_tuple(output),
                            std::forward_as_tuple(new AggValidOp(
                                _prntXform.lock(), getInputInfo(), _visitedInputs)));
    }
  }

  if (!opType || op == OpType::SQDIFFSUM) {
    const auto& output = depoutputs.at(XformOp::serializeOpType(OpType::SQDIFFSUM));
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(std::piecewise_construct,
                            std::forward_as_tuple(output),
                            std::forward_as_tuple(new AggSqDiffSumOp(
                                _prntXform.lock(), getInputInfo(), _visitedInputs)));
    }
  }

  return &_dependentOps;
}

/*********************** STDDEV dependency info ***********************/
const XformOp::DepOpDefsMap AggStdDevOp::depoutputs = {
    {XformOp::serializeOpType(OpType::VARIANCE), "varval"}};

XformOp::DepOpInfoMap AggStdDevOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, depoutputs);
}

void AggStdDevOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, depoutputs, _dependentOps, op);
}

const XformOp::DepOpMap* AggStdDevOp::_getDependencyOps(const std::string* opType) const {
  auto op = OpType::MAX_OP_TYPE;
  std::vector<AnyDataType> args;
  if (opType) {
    std::tie(op, args) = XformOp::deserializeOperatorAndProps(*opType);
  }
  CHECK_EQ(args.size(), 0u);
  if (!opType || op == OpType::VARIANCE) {
    const auto& output = depoutputs.at(XformOp::serializeOpType(OpType::VARIANCE));
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(
          std::piecewise_construct,
          std::forward_as_tuple(output),
          std::forward_as_tuple(new AggVarianceOp(
              _prntXform.lock(), getInputInfo(), _visitedInputs, is_pop_)));
    }
  }
  return &_dependentOps;
}

/******************** COUNTDISTINCT dependency info ********************/
const XformOp::DepOpDefsMap AggCountDistinctOp::depoutputs = {
    {XformOp::serializeOpType(OpType::DISTINCT), "distinctval"}};

XformOp::DepOpInfoMap AggCountDistinctOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, depoutputs);
}

void AggCountDistinctOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, depoutputs, _dependentOps, op);
}

const XformOp::DepOpMap* AggCountDistinctOp::_getDependencyOps(
    const std::string* opType) const {
  auto op = OpType::MAX_OP_TYPE;
  std::vector<AnyDataType> args;
  if (opType) {
    std::tie(op, args) = XformOp::deserializeOperatorAndProps(*opType);
  }
  CHECK_EQ(args.size(), 0u);
  if (!opType || op == OpType::DISTINCT) {
    const auto& output = depoutputs.at(XformOp::serializeOpType(OpType::DISTINCT));
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(std::piecewise_construct,
                            std::forward_as_tuple(output),
                            std::forward_as_tuple(new AggDistinctOp(
                                _prntXform.lock(), getInputInfo(), _visitedInputs)));
    }
  }
  return &_dependentOps;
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

AggQuantileOp::AggQuantileOp(
    const XformShPtr& prntXform,
    const LayoutAttrInfo& inputinfo,
    std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
    const uint16_t num_quantiles,
    const bool include_extrema,
    const bool approximate,
    const size_t num_bins)
    : AggDepOp(prntXform, inputinfo, visitedInputs, true)
    , is_median_(false)
    , props_(num_quantiles, include_extrema, approximate, num_bins)
    , depoutputs_({{serializeDepsFromProps(props_), getDefaultDepName()}}) {
  _validateInputs();
  _validateInputBuffers();
}

AggQuantileOp::AggQuantileOp(
    const XformShPtr& prntXform,
    const LayoutAttrInfo& inputinfo,
    std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
    const bool approximate,
    const size_t num_bins)
    : AggDepOp(prntXform, inputinfo, visitedInputs, true)
    , is_median_(true)
    , props_(2, false, approximate, num_bins)
    , depoutputs_({{serializeDepsFromProps(props_), getDefaultDepName()}}) {
  _validateInputs();
  _validateInputBuffers();
}

AggQuantileOp::AggQuantileOp(
    const XformShPtr& prntXform,
    const LayoutAttrInfo& inputinfo,
    std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
    const JSONLocation& json_loc)
    : AggQuantileOp(prntXform,
                    inputinfo,
                    visitedInputs,
                    Props::getNumQuantilesFromJSONObj(json_loc),
                    Props::getIncludeExtremaFromJSONObj(json_loc),
                    AggDistinctHistogramOp::Props::getApproximateFromJSONObj(json_loc),
                    AggDistinctHistogramOp::Props::getNumBinsFromJSONObj(json_loc)) {}

XformOp::DepOpInfoMap AggQuantileOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, depoutputs_);
}

void AggQuantileOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, depoutputs_, _dependentOps, op);
}

const XformOp::DepOpMap* AggQuantileOp::_getDependencyOps(
    const std::string* opType) const {
  auto op = OpType::MAX_OP_TYPE;
  std::vector<AnyDataType> args;
  if (opType) {
    std::tie(op, args) = XformOp::deserializeOperatorAndProps(*opType);
    const auto depoutputs = depoutputs_;
    CHECK(depoutputs.find(*opType) != depoutputs.end());
    CHECK_EQ(args.size(), 2u);
    CHECK_EQ(props_.approximate, args[0].getVal<bool>());
    CHECK_EQ(props_.num_bins, args[1].getVal<size_t>());
  }
  if (!opType || op == OpType::DISTINCT_HISTOGRAM) {
    const auto output = getDefaultDepName();
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(
          std::piecewise_construct,
          std::forward_as_tuple(output),
          std::forward_as_tuple(new AggDistinctHistogramOp(_prntXform.lock(),
                                                           getInputInfo(),
                                                           _visitedInputs,
                                                           props_.approximate,
                                                           props_.num_bins)));
    }
  }
  return &_dependentOps;
}

/********************* TOPK/BOTTOMK dependency info ********************/
const XformOp::DepOpDefsMap AggTopBottomKOp::depoutputs = {
    {XformOp::serializeOpType(OpType::DISTINCT_HISTOGRAM), "distincthistogramval"}};

XformOp::DepOpInfoMap AggTopBottomKOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, depoutputs);
}

void AggTopBottomKOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, depoutputs, _dependentOps, op);
}

const XformOp::DepOpMap* AggTopBottomKOp::_getDependencyOps(
    const std::string* opType) const {
  auto op = OpType::MAX_OP_TYPE;
  std::vector<AnyDataType> args;
  if (opType) {
    std::tie(op, args) = XformOp::deserializeOperatorAndProps(*opType);
  }
  CHECK_EQ(args.size(), 0u);
  if (!opType || op == OpType::DISTINCT_HISTOGRAM) {
    const auto& output =
        depoutputs.at(XformOp::serializeOpType(OpType::DISTINCT_HISTOGRAM));
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(
          std::piecewise_construct,
          std::forward_as_tuple(output),
          std::forward_as_tuple(new AggDistinctHistogramOp(
              _prntXform.lock(), getInputInfo(), _visitedInputs, false)));
    }
  }
  return &_dependentOps;
}

}  // namespace QueryRenderer
