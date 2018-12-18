#include "AggXformOp.h"
#include "../../QueryRendererContext.h"
#include "../Utils.h"
#include "BaseXform.h"

#ifdef HAVE_CUDA
#include "../../Utils/CudaUtils.h"
#endif  // HAVE_CUDA

#include <CudaMgr/CudaMgr.h>
#include <Shared/thread_count.h>
#include <boost/algorithm/string.hpp>

using ::GfxDriver::GL::GLBufferAttrType;

namespace QueryRenderer {

using ::GfxDriver::GL::GLBufferLayoutShPtr;
using ::GfxDriver::GL::GLBufferLayoutType;

namespace {

void validateDataLayoutForThrust(const AggOp* currOp,
                                 const std::string& attr,
                                 const ::GfxDriver::GL::GLBufferLayoutShPtr& dataLayout) {
  CHECK(currOp && dataLayout && dataLayout->hasAttribute(attr));

  switch (dataLayout->getLayoutType()) {
    case GLBufferLayoutType::INTERLEAVED: {
      auto& attrinfo = dataLayout->getAttributeInfo(attr);
      auto stride = static_cast<int>(dataLayout->getNumBytesPerItem());
      auto bytesz = attrinfo.typeInfo->numBytes();

      if (attrinfo.offset % bytesz != 0) {
        throw std::runtime_error(
            "An invalid alignment of the data buffer containing the attribute \"" + attr +
            "\" exists. The attribute's GL type is: " + std::string(*attrinfo.typeInfo) +
            " which has a byte size of " + std::to_string(bytesz) +
            " which does not align with its offset " + std::to_string(attrinfo.offset) +
            " in the buffer. The offset must be divisible by the attribute's byte size.");
      }

      if (stride % bytesz != 0) {
        throw std::runtime_error(
            "An invalid alignment of the data buffer containing the attribute \"" + attr +
            "\" exists. The attribute's GL type is: " + std::string(*attrinfo.typeInfo) +
            " which has a byte size of " + std::to_string(bytesz) +
            " which does not align with the stride: " + std::to_string(stride) +
            ". The stride must be divisible by the attribute's byte size.");
      }

      // NOTE: attrs in interleaved layouts are always retrieved in offset ascending order
      // when retrieved by ascending index
      int startoffset = 0;
      for (int i = 0; i < dataLayout->numAttributes(); ++i) {
        auto info = (*dataLayout)[i];
        auto numbytes = info.typeInfo->numBytes();
        auto bytediff = info.offset + info.typeInfo->numComponentBytes() - startoffset;
        if (bytediff > bytesz) {
          if (bytediff % bytesz != 0) {
            throw std::runtime_error(
                "An invalid alignment of the data buffer containing the attribute \"" +
                attr + "\" exists. The attribute's GL type is: " +
                std::string(*attrinfo.typeInfo) + " which has a byte size of " +
                std::to_string(bytesz) + " but it does not align with the attribute \"" +
                info.name + "\" which has an offset of " + std::to_string(info.offset) +
                " and a component byte size of " +
                std::to_string(info.typeInfo->numComponentBytes()) +
                " in the buffer. The offset must be divisible by the attribute's byte "
                "size.");
          }
        } else if (bytediff < bytesz) {
          CHECK_EQ((bytesz < numbytes ? numbytes % bytesz : bytesz % numbytes), 0)
              << "Invalid layout: " << attrinfo.name << ": "
              << std::string(*attrinfo.typeInfo) << ", " << info.name << ": "
              << std::string(*info.typeInfo);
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
                     << std::string(*attrinfo.typeInfo) << ", "
                     << ::boost::algorithm::join(attrs, ", ");
      }
    } break;
    case GLBufferLayoutType::SEQUENTIAL:
    case GLBufferLayoutType::CUSTOM:
      throw std::runtime_error("Data layouts of type " +
                               to_string(dataLayout->getLayoutType()) +
                               " are not currently supported for aggregation operators.");
      break;
  }
}

void validateNumOrDictEncodedStrInput(const QueryDataTableShPtr& inDataPtr,
                                      const CudaMappedBuffers::InputMap& inputs,
                                      const AggOp* currop) {
  auto dataPtr = std::dynamic_pointer_cast<BaseQueryDataTableSQLJSON>(inDataPtr);
  if (dataPtr) {
    for (const auto& inputinfo : inputs) {
      auto querydatalayout = getDataLayoutForAttribute(inDataPtr, inputinfo.attrName);
      CHECK(querydatalayout);
      const auto& typeinfo = querydatalayout->getAttrSQLTypeInfoRef(inputinfo.attrName);
      RUNTIME_EX_ASSERT(
          typeinfo.is_number() ||
              (typeinfo.is_string() && typeinfo.get_compression() == kENCODING_DICT),
          "Input \"" + inputinfo.attrName + "\" is of type " + typeinfo.get_type_name() +
              ". Only numeric types and dict-encoded strings are currently supported as "
              "inputs for "
              "aggregate transform operator " +
              to_string(currop->getOpType()) + ".");
    }
  } else {
    XformOp::validateNumericGLType(inDataPtr, inputs, currop);
  }
}

// TODO(croot): add to a utility somewhere?
SQLTypeInfo getFltEquivType(const SQLTypeInfo& type) {
  switch (type.get_size()) {
    case 1:
    case 2:
    case 4:
      return SQLTypeInfo(kFLOAT, type.get_notnull());
    case 8:
      return SQLTypeInfo(kDOUBLE, type.get_notnull());
  }
  CHECK(false) << "Cannot determine floating-pt equivalent type for sql type "
               << type.get_type_name() << " of size: " << type.get_size();
  return SQLTypeInfo();
}

#ifdef HAVE_CUDA
template <typename AggOpClass, typename... Targs>
const XformOp::EvalResult evaluateThrustOperatorFromDepResults(
    AggOpClass* agg_op,
    const XformShPtr& prnt_xform,
    const CudaMappedBuffers::InputMap& inputs,
    const CudaMgr_Namespace::CudaMgr* cuda_mgr,
    QueryRendererContext* ctx,
    const std::string& evaluator_name,
    const bool must_have_data,
    const OpEvaluatorShPtr& dep_op,
    Targs&&... Fargs) {
  CHECK(prnt_xform);
  CHECK_EQ(inputs.size(), 1);
  const auto inputitr = inputs.begin();
  OpEvaluatorShPtr op_eval;
  bool eval_finished = true;

  std::string serialized_op_str;
  const auto is_distrib_render = ctx->isLeafRender() || ctx->isAggregatorRender();
  if (is_distrib_render &&
      ctx->hasAggData(evaluator_name,
                      prnt_xform->getSourceDataTableName(),
                      inputitr->attrName,
                      (serialized_op_str = XformOp::serializeOperatorProps(agg_op)),
                      QueryRendererContext::DistribDataAggMode::POST_AGGREGATION)) {
    const auto& data =
        ctx->getAggData(evaluator_name,
                        prnt_xform->getSourceDataTableName(),
                        inputitr->attrName,
                        serialized_op_str,
                        QueryRendererContext::DistribDataAggMode::POST_AGGREGATION);
    op_eval = thrust::ThrustOpEvaluator::createEvaluatorFromData(agg_op, data);
  } else {
    CHECK(dep_op);
    const auto& results = dep_op->getResults();
    if (results.size()) {
      auto& cudaCtxVector = cuda_mgr->getDeviceContexts();
      // TODO(croot): have a better metric for which gpu to use here
      // Use the one with less gpu memory?
      // Defaulting to the first for now.
      CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cudaCtxVector[0]), 0);
      op_eval =
          thrust::ThrustDepResultOpEvaluator::createEvaluator(agg_op, dep_op, Fargs...);

      if (is_distrib_render) {
        ctx->setAggData(evaluator_name,
                        prnt_xform->getSourceDataTableName(),
                        inputitr->attrName,
                        serialized_op_str,
                        op_eval->getResults(),
                        ctx->isAggregatorRender()
                            ? QueryRendererContext::DistribDataAggMode::POST_AGGREGATION
                            : QueryRendererContext::DistribDataAggMode::PRE_AGGREGATION);
        eval_finished = ctx->isAggregatorRender();
      }
    } else if (!must_have_data) {
      op_eval = thrust::ThrustOpEvaluator::createEmptyEvaluator(agg_op);
    } else {
      throw OpEmptyDataError("There is no data for operator " +
                             to_string(agg_op->getOpType()) + ".");
    }
  }
  return {eval_finished, op_eval};
}

template <typename AggOpClass, typename... Targs>
const XformOp::EvalResult evaluateThrustOperator(
    AggOpClass* agg_op,
    const XformShPtr& prnt_xform,
    const CudaMappedBuffers::InputMap& inputs,
    const CudaMgr_Namespace::CudaMgr* cudamgr,
    QueryRendererContext* ctx,
    const std::string& evaluator_name,
    CudaMappedBuffers* mapped_buffers,
    const bool must_have_data,
    Targs&&... Fargs) {
  CHECK(prnt_xform);
  CHECK_EQ(inputs.size(), 1);
  const auto inputitr = inputs.begin();
  OpEvaluatorShPtr op_eval;
  bool eval_finished = true;
  const auto is_distrib_render = ctx->isLeafRender() || ctx->isAggregatorRender();

  std::string serialized_op_str;
  if (is_distrib_render &&
      ctx->hasAggData(evaluator_name,
                      prnt_xform->getSourceDataTableName(),
                      inputitr->attrName,
                      (serialized_op_str = XformOp::serializeOperatorProps(agg_op)),
                      QueryRendererContext::DistribDataAggMode::POST_AGGREGATION)) {
    const auto& data =
        ctx->getAggData(evaluator_name,
                        prnt_xform->getSourceDataTableName(),
                        inputitr->attrName,
                        serialized_op_str,
                        QueryRendererContext::DistribDataAggMode::POST_AGGREGATION);
    op_eval = thrust::ThrustOpEvaluator::createEvaluatorFromData(agg_op, data);
  } else {
    auto bufferInfo =
        mapped_buffers->getCudaBuffersForInputs(prnt_xform->getInputDataTable(), inputs);
    if (bufferInfo.size()) {
      CHECK_EQ(bufferInfo.size(), 1);
      auto itr = bufferInfo.begin();
      if (itr->bufferDataMap.size()) {
        auto createfunc =
            std::bind(thrust::ThrustOpEvaluator::createEvaluator<AggOpClass, Targs...>,
                      agg_op,
                      std::placeholders::_1,
                      std::placeholders::_2,
                      *itr,
                      std::placeholders::_3,
                      std::placeholders::_4,
                      std::forward<Targs>(Fargs)...);
        auto& cudaCtxVector = cudamgr->getDeviceContexts();
        auto dowork = [&cudaCtxVector, &createfunc](const auto& gpuitem) {
          CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cudaCtxVector[gpuitem.first]),
                                   gpuitem.first);
          return createfunc(gpuitem.second.thrustDataPtr,
                            gpuitem.second.numbytes,
                            gpuitem.second.buf,
                            gpuitem.second.invalidKey);
        };
        if (itr->bufferDataMap.size() > 1) {
          std::vector<std::future<OpEvaluatorShPtr>> perGpuThreads;
          for (auto& item : itr->bufferDataMap) {
            perGpuThreads.push_back(std::async(std::launch::async, dowork, item));
          }

          std::vector<OpEvaluatorShPtr> threadEvaluators;
          for (auto& perGpuThread : perGpuThreads) {
            threadEvaluators.push_back(perGpuThread.get());
          }
          op_eval = AggOpClass::Evaluator::mergeEvaluators(threadEvaluators);
        } else {
          op_eval = dowork(*(itr->bufferDataMap.begin()));
        }
      } else if (!must_have_data) {
        op_eval = thrust::ThrustOpEvaluator::createEmptyEvaluator(agg_op);
      } else {
        throw OpEmptyDataError("There is no data for operator " +
                               to_string(agg_op->getOpType()) + ".");
      }

      if (is_distrib_render) {
        ctx->setAggData(evaluator_name,
                        prnt_xform->getSourceDataTableName(),
                        itr->attrName,
                        serialized_op_str,
                        op_eval->getResults(),
                        ctx->isAggregatorRender()
                            ? QueryRendererContext::DistribDataAggMode::POST_AGGREGATION
                            : QueryRendererContext::DistribDataAggMode::PRE_AGGREGATION);
        eval_finished = ctx->isAggregatorRender();
      }
    } else {
      if (is_distrib_render) {
        eval_finished = false;
        ctx->setAggData(
            evaluator_name,
            prnt_xform->getSourceDataTableName(),
            inputitr->attrName,
            serialized_op_str,
            thrust::ThrustOpEvaluator::createNullEvaluator(agg_op)->getResults(),
            QueryRendererContext::DistribDataAggMode::PRE_AGGREGATION);
      } else if (!must_have_data) {
        op_eval = thrust::ThrustOpEvaluator::createEmptyEvaluator(agg_op);
      } else {
        throw OpEmptyDataError("There is no data for operator " +
                               to_string(agg_op->getOpType()) + ".");
      }
    }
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
  CHECK_EQ(_inputs.size(), 1);
  const auto itr = _inputs.begin();
  auto layout = getDataLayoutForAttribute(inDataPtr, itr->attrName);
  if (layout) {
    return layout->getAttrSQLTypeInfoRef(itr->attrName);
  }
  return QueryDataLayout::render_type_to_sql_type(
      inDataPtr->getAttributeGLType(itr->attrName));
}

GLBufferAttrType AggOp::getOutputGLType() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  CHECK_EQ(_inputs.size(), 1);

  const auto itr = _inputs.begin();
  if (!inDataPtr->hasAttribute(itr->attrName)) {
    auto ctx = getRenderContext();
    CHECK(ctx->isAggregatorRender() || ctx->isLeafRender());
    auto layout = getDataLayoutForAttribute(inDataPtr, itr->attrName);
    CHECK(layout) << "attr: \"" << itr->attrName << "\", op: " << to_string(getOpType());
    return layout->getBufferLayout()->getAttributeType(itr->attrName);
  }
  return inDataPtr->getAttributeGLType(itr->attrName);
}

void AggOp::_validateInputBuffers() {
  if (!_visitedInputs) {
    _visitedInputs.reset(new std::unordered_set<std::string>());
  }
  for (auto& input : _inputs) {
    if (_visitedInputs->find(input.attrName) == _visitedInputs->end()) {
      validateDataLayoutForThrust(this, input.attrName, input.dataLayout);
      _visitedInputs->insert(input.attrName);
    }
  }
}

/*********************** COUNT evaluation ***********************/
#ifndef HAVE_CUDA
// TODO(croot): support thrust-based op evaluation without CUDA
void AggCountOp::Evaluator::runOp(
    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
    const size_t numbytes,
    const CudaMappedBuffers::InputInfo& inputinfo,
    const QueryDataType columnDataType,
    const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
    const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) {
  THROW_RUNTIME_EX("Count op is not implemented yet without CUDA.");
}
#endif  // HAVE_CUDA

void AggCountOp::_validateInputs() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  validateNumOrDictEncodedStrInput(inDataPtr, _inputs, this);
}

const XformOp::EvalResult AggCountOp::_evaluate(
    const std::string& evaluatorName,
    CudaMappedBuffers* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  try {
    return evaluateThrustOperator(this,
                                  _prntXform.lock(),
                                  _inputs,
                                  getCudaMgr(),
                                  getRenderContext(),
                                  evaluatorName,
                                  mappedBuffers,
                                  false);
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) +
                     ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
#endif  // HAVE_CUDA
  return {true, nullptr};
}

/*********************** VALID evaluation ***********************/
#ifndef HAVE_CUDA
// TODO(croot): support thrust-based op evaluation without CUDA
void AggValidOp::Evaluator::runOp(
    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
    const size_t numbytes,
    const CudaMappedBuffers::InputInfo& inputinfo,
    const QueryDataType columnDataType,
    const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
    const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) {
  THROW_RUNTIME_EX("Valid op is not implemented yet without CUDA.");
}
#endif  // HAVE_CUDA

void AggValidOp::_validateInputs() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  validateNumOrDictEncodedStrInput(inDataPtr, _inputs, this);
}

const XformOp::EvalResult AggValidOp::_evaluate(
    const std::string& evaluatorName,
    CudaMappedBuffers* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  try {
    return evaluateThrustOperator(this,
                                  _prntXform.lock(),
                                  _inputs,
                                  getCudaMgr(),
                                  getRenderContext(),
                                  evaluatorName,
                                  mappedBuffers,
                                  false);
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) +
                     ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
#endif  // HAVE_CUDA
  return {true, nullptr};
}

/*********************** MISSING evaluation ***********************/
#ifndef HAVE_CUDA
// TODO(croot): support thrust-based op evaluation without CUDA
void AggMissingOp::Evaluator::runOp(
    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
    const size_t numbytes,
    const CudaMappedBuffers::InputInfo& inputinfo,
    const QueryDataType columnDataType,
    const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
    const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) {
  THROW_RUNTIME_EX("Missing op is not implemented yet without CUDA.");
}
#endif  // HAVE_CUDA

void AggMissingOp::_validateInputs() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  validateNumOrDictEncodedStrInput(inDataPtr, _inputs, this);
}

const XformOp::EvalResult AggMissingOp::_evaluate(
    const std::string& evaluatorName,
    CudaMappedBuffers* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  try {
    return evaluateThrustOperator(this,
                                  _prntXform.lock(),
                                  _inputs,
                                  getCudaMgr(),
                                  getRenderContext(),
                                  evaluatorName,
                                  mappedBuffers,
                                  false);
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) +
                     ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
#endif  // HAVE_CUDA
  return {true, nullptr};
}

/*********************** MIN evaluation ***********************/
#ifndef HAVE_CUDA
// TODO(croot): support thrust-based op evaluation without CUDA
void AggMinOp::Evaluator::runOp(
    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
    const size_t numbytes,
    const CudaMappedBuffers::InputInfo& inputinfo,
    const QueryDataType columnDataType,
    const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
    const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) {
  THROW_RUNTIME_EX("Min op is not implemented yet without CUDA.");
}
#endif  // HAVE_CUDA

void AggMinOp::Evaluator::merge(const OpEvaluator& op) {
  const auto& op_results = op.getResults();
  checkSingleValueResultsForMerge(results_, op_results);
  *(results_[0]) = std::min(*(results_[0]), *(op_results[0]));
}

void AggMinOp::Evaluator::validateData(const AggDataList& data) {
  checkSingleValueResults(data);
  CHECK(!data[0]->isVector());
}

void AggMinOp::Evaluator::initWithEmptyData() {
  results_ = {
      std::make_shared<AnyDataType>(QueryDataType::INT, std::numeric_limits<int>::max())};
}

const XformOp::EvalResult AggMinOp::_evaluate(
    const std::string& evaluatorName,
    CudaMappedBuffers* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  try {
    return evaluateThrustOperator(this,
                                  _prntXform.lock(),
                                  _inputs,
                                  getCudaMgr(),
                                  getRenderContext(),
                                  evaluatorName,
                                  mappedBuffers,
                                  true);
  } catch (OpEmptyDataError& err) {
    throw err;
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) +
                     ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
#endif  // HAVE_CUDA
  return {true, nullptr};
}

/*********************** MAX evaluation ***********************/
#ifndef HAVE_CUDA
// TODO(croot): support thrust-based op evaluation without CUDA
void AggMaxOp::Evaluator::runOp(
    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
    const size_t numbytes,
    const CudaMappedBuffers::InputInfo& inputinfo,
    const QueryDataType columnDataType,
    const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
    const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) {
  THROW_RUNTIME_EX("Max op is not implemented yet without CUDA.");
}
#endif  // HAVE_CUDA

void AggMaxOp::Evaluator::merge(const OpEvaluator& op) {
  const auto& op_results = op.getResults();
  checkSingleValueResultsForMerge(results_, op_results);
  *(results_[0]) = std::max(*(results_[0]), *(op_results[0]));
}

void AggMaxOp::Evaluator::validateData(const AggDataList& data) {
  checkSingleValueResults(data);
  CHECK(!data[0]->isVector());
}

void AggMaxOp::Evaluator::initWithEmptyData() {
  results_ = {std::make_shared<AnyDataType>(QueryDataType::INT,
                                            std::numeric_limits<int>::lowest())};
}

const XformOp::EvalResult AggMaxOp::_evaluate(
    const std::string& evaluatorName,
    CudaMappedBuffers* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  try {
    return evaluateThrustOperator(this,
                                  _prntXform.lock(),
                                  _inputs,
                                  getCudaMgr(),
                                  getRenderContext(),
                                  evaluatorName,
                                  mappedBuffers,
                                  true);
  } catch (OpEmptyDataError& err) {
    throw err;
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) +
                     ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
#endif  // HAVE_CUDA
  return {true, nullptr};
}

/*********************** SUM evaluation ***********************/
#ifndef HAVE_CUDA
// TODO(croot): support thrust-based op evaluation without CUDA
void AggSumOp::Evaluator::runOp(
    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
    const size_t numbytes,
    const CudaMappedBuffers::InputInfo& inputinfo,
    const QueryDataType columnDataType,
    const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
    const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) {
  THROW_RUNTIME_EX("Sum op is not implemented yet without CUDA.");
}
#endif  // HAVE_CUDA

const XformOp::EvalResult AggSumOp::_evaluate(
    const std::string& evaluatorName,
    CudaMappedBuffers* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  try {
    return evaluateThrustOperator(this,
                                  _prntXform.lock(),
                                  _inputs,
                                  getCudaMgr(),
                                  getRenderContext(),
                                  evaluatorName,
                                  mappedBuffers,
                                  false);
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) +
                     ": Got an error during operator evaluation: " + err.what());
  }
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
    const std::string& sumattr,
    const std::string* const nullcountattr) {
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
  CHECK_EQ(cntresult.size(), 1);
  CHECK(cntresult[0]);
  CHECK(sumresult[0]);

  switch (sumresult[0]->getType()) {
    case QueryDataType::INT:
    case QueryDataType::UINT:
    case QueryDataType::FLOAT: {
      auto denom = cntresult[0]->getVal<float>();
      CHECK_NE(denom, getNullValue<float>());
      if (!denom) {
        if (nullcountattr) {
          auto nullcnt_itr = dependencyResults.find(*nullcountattr);
          if (nullcnt_itr != dependencyResults.end()) {
            const auto& nullcnt_result = nullcnt_itr->second->getResults();
            auto nullcnt = nullcnt_result[0]->getVal<uint64_t>();
            if (nullcnt) {
              op->results_ = {std::make_shared<AnyDataType>(QueryDataType::FLOAT,
                                                            getNullValue<float>())};
              break;
            }
          }
        }
        op->results_ = {std::make_shared<AnyDataType>(QueryDataType::FLOAT, 0.0f)};
      } else {
        op->results_ = {std::make_shared<AnyDataType>(
            QueryDataType::FLOAT, sumresult[0]->getVal<float>() / denom)};
      }
    } break;
    case QueryDataType::INT64:
    case QueryDataType::UINT64:
    case QueryDataType::DOUBLE: {
      auto denom = cntresult[0]->getVal<double>();
      CHECK_NE(denom, getNullValue<double>());
      if (!denom) {
        if (nullcountattr) {
          auto nullcnt_itr = dependencyResults.find(*nullcountattr);
          if (nullcnt_itr != dependencyResults.end()) {
            const auto& nullcnt_result = nullcnt_itr->second->getResults();
            auto nullcnt = nullcnt_result[0]->getVal<uint64_t>();
            if (nullcnt) {
              op->results_ = {std::make_shared<AnyDataType>(QueryDataType::DOUBLE,
                                                            getNullValue<double>())};
              break;
            }
          }
        }
        op->results_ = {std::make_shared<AnyDataType>(QueryDataType::DOUBLE, 0.0)};
      } else {
        op->results_ = {std::make_shared<AnyDataType>(
            QueryDataType::DOUBLE, sumresult[0]->getVal<double>() / denom)};
      }
    } break;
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
    CudaMappedBuffers* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
  auto nullcntitr = depoutputs.find(XformOp::serializeOpType(OpType::COUNT_MISSING));
  try {
    return {true,
            Evaluator::create(
                this,
                dependencyResults,
                depoutputs.at(XformOp::serializeOpType(OpType::COUNT_VALID)),
                depoutputs.at(XformOp::serializeOpType(OpType::SUM)),
                nullcntitr != depoutputs.end() ? &nullcntitr->second : nullptr)};
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) +
                     ": Got an error during operator evaluation: " + err.what());
  }
  return {true, nullptr};
}

/**************** SQDIFFSUM evaluation (variance dependency only) ******************/
#ifndef HAVE_CUDA
// TODO(croot): support thrust-based op evaluation without CUDA
void AggSqDiffSumOp::Evaluator::runOp(
    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
    const size_t numbytes,
    const CudaMappedBuffers::InputInfo& inputinfo,
    const QueryDataType columnDataType,
    const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
    const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) {
  THROW_RUNTIME_EX("SqDiffSum op is not implemented yet without CUDA.");
}
#endif  // HAVE_CUDA

AggSqDiffSumOp::Evaluator::Evaluator(const AggSqDiffSumOp* prnt_xform_op,
                                     const int64_t invalid_key,
                                     const OpEvaluatorShPtr& avgOp)
    : ThrustSumOpEvaluator(prnt_xform_op, invalid_key) {
  CHECK(avgOp);
  const auto& avgResults = avgOp->getResults();
  CHECK_EQ(avgResults.size(), 1);
  avg_result_ = avgResults[0];
  CHECK(avg_result_);
}

SQLTypeInfo AggSqDiffSumOp::getOutputType() const {
  return getFltEquivType(AggOp::getOutputType());
}

const XformOp::EvalResult AggSqDiffSumOp::_evaluate(
    const std::string& evaluatorName,
    CudaMappedBuffers* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  try {
    auto avgitr =
        dependencyResults.find(depoutputs.at(XformOp::serializeOpType(OpType::AVG)));
    CHECK(avgitr != dependencyResults.end());
    CHECK(avgitr->second);
    return evaluateThrustOperator(this,
                                  _prntXform.lock(),
                                  _inputs,
                                  getCudaMgr(),
                                  getRenderContext(),
                                  evaluatorName,
                                  mappedBuffers,
                                  false,
                                  avgitr->second);
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) +
                     ": Got an error during operator evaluation: " + err.what());
  }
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
    const std::string* const nullcountattr,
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
  CHECK_EQ(cntresult.size(), 1);
  CHECK(cntresult[0]);
  CHECK(sumresult[0]);

  switch (sumresult[0]->getType()) {
    case QueryDataType::INT:
    case QueryDataType::UINT:
    case QueryDataType::FLOAT: {
      auto denom = cntresult[0]->getVal<float>();
      CHECK_NE(denom, getNullValue<float>());
      if (!denom) {
        if (nullcountattr) {
          auto nullcnt_itr = dependencyResults.find(*nullcountattr);
          if (nullcnt_itr != dependencyResults.end()) {
            const auto& nullcnt_result = nullcnt_itr->second->getResults();
            auto nullcnt = nullcnt_result[0]->getVal<uint64_t>();
            if (nullcnt) {
              op->results_ = {std::make_shared<AnyDataType>(QueryDataType::FLOAT,
                                                            getNullValue<float>())};
              break;
            }
          }
        }
      }
      if (!is_pop) {
        denom -= 1;
      }
      float val = 0.0f;
      if (denom > 0) {
        val = sumresult[0]->getVal<float>() / denom;
      }
      op->results_ = {std::make_shared<AnyDataType>(QueryDataType::FLOAT, val)};
    } break;
    case QueryDataType::INT64:
    case QueryDataType::UINT64:
    case QueryDataType::DOUBLE: {
      auto denom = cntresult[0]->getVal<double>();
      CHECK_NE(denom, getNullValue<double>());
      if (!denom) {
        if (nullcountattr) {
          auto nullcnt_itr = dependencyResults.find(*nullcountattr);
          if (nullcnt_itr != dependencyResults.end()) {
            const auto& nullcnt_result = nullcnt_itr->second->getResults();
            auto nullcnt = nullcnt_result[0]->getVal<uint64_t>();
            if (nullcnt) {
              op->results_ = {std::make_shared<AnyDataType>(QueryDataType::DOUBLE,
                                                            getNullValue<double>())};
              break;
            }
          }
        }
      }
      if (!is_pop) {
        denom -= 1;
      }
      double val = 0.0f;
      if (denom > 0) {
        val = sumresult[0]->getVal<double>() / denom;
      }
      op->results_ = {std::make_shared<AnyDataType>(QueryDataType::DOUBLE, val)};
    } break;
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
    CudaMappedBuffers* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
  auto nullcntitr = depoutputs.find(XformOp::serializeOpType(OpType::COUNT_MISSING));
  try {
    return {
        true,
        Evaluator::create(this,
                          dependencyResults,
                          depoutputs.at(XformOp::serializeOpType(OpType::COUNT_VALID)),
                          depoutputs.at(XformOp::serializeOpType(OpType::SQDIFFSUM)),
                          nullcntitr != depoutputs.end() ? &nullcntitr->second : nullptr,
                          is_pop_)};
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) +
                     ": Got an error during operator evaluation: " + err.what());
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
  CHECK_EQ(varresult.size(), 1);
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
    } break;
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
    } break;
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
    CudaMappedBuffers* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
  try {
    return {true,
            Evaluator::create(this,
                              dependencyResults,
                              depoutputs.at(XformOp::serializeOpType(OpType::VARIANCE)),
                              is_pop_)};
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) +
                     ": Got an error during operator evaluation: " + err.what());
  }
  return {true, nullptr};
}

/*********************** DISTINCT evaluation **********************/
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
      CHECK_EQ(results.size(), 1);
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
        CHECK_EQ(results.size(), 1);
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
}  // namespace

#ifndef HAVE_CUDA
// TODO(croot): support thrust-based op evaluation without CUDA
void AggDistinctOp::Evaluator::runOp(
    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
    const size_t numbytes,
    const CudaMappedBuffers::InputInfo& inputinfo,
    const QueryDataType columnDataType,
    const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
    const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) {
  THROW_RUNTIME_EX("Distinct op is not implemented yet without CUDA.");
}
#endif  // HAVE_CUDA

OpEvaluatorShPtr AggDistinctOp::Evaluator::mergeEvaluators(
    std::vector<OpEvaluatorShPtr>& evaluator_data) {
  auto elemitr = evaluator_data.begin();
  auto op_eval = *elemitr;
  CHECK(op_eval);
  // NOTE: a valid result in op will be checked in op.getResult()
  auto opresults = op_eval->getResults();
  CHECK_EQ(opresults.size(), 1);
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

void AggDistinctOp::Evaluator::validateData(const AggDataList& data) {
  checkSingleValueResults(data);
  CHECK(data[0]->isVector());
}
void AggDistinctOp::Evaluator::initWithEmptyData() {
  results_ = {std::make_shared<AnyDataType>(std::vector<int>())};
}

void AggDistinctOp::_validateInputs() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  validateNumOrDictEncodedStrInput(inDataPtr, _inputs, this);
}

const XformOp::EvalResult AggDistinctOp::_evaluate(
    const std::string& evaluatorName,
    CudaMappedBuffers* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  try {
    return evaluateThrustOperator(this,
                                  _prntXform.lock(),
                                  _inputs,
                                  getCudaMgr(),
                                  getRenderContext(),
                                  evaluatorName,
                                  mappedBuffers,
                                  false);
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) +
                     ": Got an error during operator evaluation: " + err.what());
  }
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
  CHECK_EQ(distinctresult.size(), 1);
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
    CudaMappedBuffers* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
  try {
    return {true,
            Evaluator::create(this,
                              dependencyResults,
                              depoutputs.at(XformOp::serializeOpType(OpType::DISTINCT)))};
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) +
                     ": Got an error during operator evaluation: " + err.what());
  }
  return {true, nullptr};
}

/******************* DISTINCT_HISTOGRAM evaluation ******************/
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
    const auto cnt_max = std::numeric_limits<int>::max();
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
          CHECK_GE(*first_cnts1, 0) << *first_cnts1;
          CHECK_LE(*first_cnts1, cnt_max) << *first_cnts1;
          CHECK_GE(*(last_cnts1 - 1), 0) << *(last_cnts1 - 1);
          CHECK_LE(*(last_cnts1 - 1), cnt_max) << *(last_cnts1 - 1);
        }
        std::copy(first_cnts1, last_cnts1, cnts_first);
        return;
      }
      if (*first_vals2 == *first_vals1) {
        *values_first = *first_vals2++;
        CHECK_GE(*first_cnts1, 0) << *first_cnts1;
        CHECK_LE(*first_cnts1, cnt_max) << *first_cnts1;
        CHECK_GE(*first_cnts2, 0) << *first_cnts2;
        CHECK_LE(*first_cnts2, cnt_max) << *first_cnts2;
        *cnts_first = *first_cnts1++ + *first_cnts2++;
        ++first_vals1;
      } else if (*first_vals2 < *first_vals1) {
        CHECK_GE(*first_cnts2, 0) << *first_cnts2;
        CHECK_LE(*first_cnts2, cnt_max) << *first_cnts2;
        *values_first = *first_vals2++;
        *cnts_first = *first_cnts2++;
      } else {
        CHECK_GE(*first_cnts1, 0) << *first_cnts1;
        CHECK_LE(*first_cnts1, cnt_max) << *first_cnts1;
        *values_first = *first_vals1++;
        *cnts_first = *first_cnts1++;
      }
    }
    std::copy(first_vals2, last_vals2, values_first);
    if (first_cnts2 != last_cnts2) {
      CHECK_GE(*first_cnts2, 0) << *first_cnts2;
      CHECK_LE(*first_cnts2, cnt_max) << *first_cnts2;
      CHECK_GE(*(last_cnts2 - 1), 0) << *(last_cnts2 - 1);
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
      CHECK_EQ(results.size(), 2);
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
        CHECK_EQ(results.size(), 2);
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

#ifndef HAVE_CUDA
// TODO(croot): support thrust-based op evaluation without CUDA
void AggDistinctHistogramOp::Evaluator::runOp(
    const ::thrust::device_ptr<int8_t>& thrustDataPtr,
    const size_t numbytes,
    const CudaMappedBuffers::InputInfo& inputinfo,
    const QueryDataType columnDataType,
    const ::GfxDriver::GL::GLLayoutManagerBuffer* buf,
    const std::shared_ptr<thrust::ThrustVboColumn<int64_t, 1>>& keyCol) {
  THROW_RUNTIME_EX("DinstinctHistogram op is not implemented yet without CUDA.");
}
#endif  // HAVE_CUDA

OpEvaluatorShPtr AggDistinctHistogramOp::Evaluator::mergeEvaluators(
    std::vector<OpEvaluatorShPtr>& evaluator_data) {
  auto elemitr = evaluator_data.begin();
  auto op_eval = *elemitr;
  CHECK(op_eval);
  // NOTE: a valid result in op will be checked in op.getResult()
  auto opresults = op_eval->getResults();
  CHECK_EQ(opresults.size(), 2);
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
    } break;
    case QueryDataType::UINT: {
      const auto result = DistinctHistogramResultsUnion<
          QueryDataTypeSelector<QueryDataType::UINT>::type>::apply_union(evaluator_data,
                                                                         *opresults[0],
                                                                         *opresults[1]);
      opresults[0]->set(std::move(result.first));
      opresults[1]->set(std::move(result.second));
    } break;
    case QueryDataType::FLOAT: {
      const auto result = DistinctHistogramResultsUnion<
          QueryDataTypeSelector<QueryDataType::FLOAT>::type>::apply_union(evaluator_data,
                                                                          *opresults[0],
                                                                          *opresults[1]);
      opresults[0]->set(std::move(result.first));
      opresults[1]->set(std::move(result.second));
    } break;
    case QueryDataType::DOUBLE: {
      const auto result = DistinctHistogramResultsUnion<
          QueryDataTypeSelector<QueryDataType::DOUBLE>::type>::apply_union(evaluator_data,
                                                                           *opresults[0],
                                                                           *opresults[1]);
      opresults[0]->set(std::move(result.first));
      opresults[1]->set(std::move(result.second));
    } break;
    case QueryDataType::UINT64: {
      const auto result = DistinctHistogramResultsUnion<
          QueryDataTypeSelector<QueryDataType::UINT64>::type>::apply_union(evaluator_data,
                                                                           *opresults[0],
                                                                           *opresults[1]);
      opresults[0]->set(std::move(result.first));
      opresults[1]->set(std::move(result.second));
    } break;
    case QueryDataType::INT64: {
      const auto result = DistinctHistogramResultsUnion<
          QueryDataTypeSelector<QueryDataType::INT64>::type>::apply_union(evaluator_data,
                                                                          *opresults[0],
                                                                          *opresults[1]);
      opresults[0]->set(std::move(result.first));
      opresults[1]->set(std::move(result.second));
    } break;
    default:
      CHECK(false) << opresults[0]->getType();
      break;
  }
  return op_eval;
}

void AggDistinctHistogramOp::Evaluator::validateData(const AggDataList& data) {
  CHECK_EQ(data.size(), 2);
  CHECK(data[0] != nullptr);
  CHECK(data[1] != nullptr);
  CHECK(data[0]->isVector());
  CHECK(data[1]->isVector());
  CHECK(data[1]->getType() == QueryDataType::UINT ||
        data[1]->getType() == QueryDataType::INT)
      << data[1]->getType();
}

void AggDistinctHistogramOp::Evaluator::initWithEmptyData() {
  results_ = {std::make_shared<AnyDataType>(std::vector<int>()),
              std::make_shared<AnyDataType>(std::vector<uint32_t>())};
}

void AggDistinctHistogramOp::_validateInputs() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  validateNumOrDictEncodedStrInput(inDataPtr, _inputs, this);
}

const XformOp::EvalResult AggDistinctHistogramOp::_evaluate(
    const std::string& evaluatorName,
    CudaMappedBuffers* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  try {
    return evaluateThrustOperator(this,
                                  _prntXform.lock(),
                                  _inputs,
                                  getCudaMgr(),
                                  getRenderContext(),
                                  evaluatorName,
                                  mappedBuffers,
                                  false,
                                  props_);
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) +
                     ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
#endif  // HAVE_CUDA
  return {true, nullptr};
}

decltype(AggDistinctHistogramOp::Props::approximate)
AggDistinctHistogramOp::Props::getApproximateFromJSONObj(const rapidjson::Value& json) {
  CHECK(json.IsObject());

  std::remove_const<decltype(num_bins)>::type json_approx = defaultApproximate();
  const auto itr = json.FindMember("approximate");
  if (itr != json.MemberEnd()) {
    if (!itr->value.IsBool()) {
      throw std::runtime_error(
          "The \"approximate\" property of the aggregator operator " +
          RapidJSONUtils::getObjAsString(json) + " must be a boolean.");
    }
    json_approx = itr->value.GetBool();
  }

  return json_approx;
}

decltype(AggDistinctHistogramOp::Props::num_bins)
AggDistinctHistogramOp::Props::getNumBinsFromJSONObj(const rapidjson::Value& json) {
  CHECK(json.IsObject());

  std::remove_const<decltype(num_bins)>::type json_num_bins = defaultNumBins();
  const auto itr = json.FindMember("numBins");
  if (itr != json.MemberEnd()) {
    if (!itr->value.IsUint()) {
      throw std::runtime_error("The \"numBins\" property of the aggregator operator " +
                               RapidJSONUtils::getObjAsString(json) +
                               " must be an integer between 1 and 10000.");
    }

    json_num_bins = itr->value.GetUint();
    if (json_num_bins < 1 || json_num_bins > 10000) {
      throw std::runtime_error("The \"numBins\" property of the aggregator operator " +
                               RapidJSONUtils::getObjAsString(json) +
                               " must be an integer between 1 and 10000.");
    }
  }

  return json_num_bins;
}

AggDistinctHistogramOp::Props::Props(const std::vector<AnyDataType>& deserializedProps)
    : Props() {
  CHECK_EQ(deserializedProps.size(), 2);
  CHECK(deserializedProps[0].getType() == QueryDataType::BOOL);
  CHECK(deserializedProps[1].getType() == QueryDataType::UINT);
  const_cast<bool&>(approximate) = deserializedProps[0].getVal<bool>();
  const_cast<size_t&>(num_bins) = deserializedProps[1].getVal<size_t>();
}

void AggDistinctHistogramOp::Props::serialize(std::stringstream& ss) const {
  ss << " " << approximate << " " << num_bins;
}

std::vector<AnyDataType> AggDistinctHistogramOp::Props::deserialize(
    std::istringstream& ss) {
  std::remove_const<decltype(approximate)>::type approximate;
  std::remove_const<decltype(num_bins)>::type num_bins;
  ss >> approximate;
  ss >> num_bins;
  return {AnyDataType(QueryDataType::BOOL, approximate),
          AnyDataType(QueryDataType::UINT, static_cast<unsigned int>(num_bins))};
}

void AggDistinctHistogramOp::serializePropsFromJSONObj(std::stringstream& ss,
                                                       const rapidjson::Value& json) {
  Props props(json);
  props.serialize(ss);
}

/****************** MEDIAN/QUANTILE evaluation ********************/
namespace {
template <typename T>
std::vector<T> getQuantilesFromDistinctHistogram(
    const AnyDataType& distinct_vals,
    const std::vector<uint32_t>& distinct_cnts,
    const uint64_t population_size,
    const AggQuantileOp::Props& props) {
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
    CHECK_EQ(quantiles.size(), props.num_quantiles + 1);
  } else {
    CHECK_EQ(quantiles.size(), props.num_quantiles - 1);
  }
  return quantiles;
}

std::vector<std::shared_ptr<AnyDataType>> buildQuantileResultFromDistinctHistogramResults(
    const std::vector<std::shared_ptr<AnyDataType>>& distinctresult,
    const AggQuantileOp::Props& props) {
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
    CHECK_GT(itemcnt, 0) << itemcnt;
    CHECK_LE(itemcnt, std::numeric_limits<int>::max()) << itemcnt;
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

OpEvaluatorShPtr AggQuantileOp::Evaluator::create(
    const AggQuantileOp* prnt_xform_op,
    const XformOp::EvaluatedDepOpMap& dependencyResults,
    const std::string& distincthistogramattr,
    const Props& props) {
  std::shared_ptr<Evaluator> evalop(new Evaluator(prnt_xform_op, props));

  auto distinctitr = dependencyResults.find(distincthistogramattr);
  CHECK(distinctitr != dependencyResults.end());

  // NOTE: not checking that varresult are defined
  // because the getResult() call does that
  const auto& distinctresult = distinctitr->second->getResults();
  CHECK_EQ(distinctresult.size(), 2);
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

    auto cuda_mgr = prnt_xform_op->getCudaMgr();
    auto& cudaCtxVector = cuda_mgr->getDeviceContexts();
    // TODO(croot): have a better metric for which gpu to use here
    // Use the one with less gpu memory?
    // Defaulting to the first for now.
    CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cudaCtxVector[0]), 0);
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
void AggQuantileOp::Evaluator::runOpFromHistogramResults(
    const std::vector<std::shared_ptr<AnyDataType>>& distinct_histogram_results) {
  THROW_RUNTIME_EX("Quantile op parallel execution is not implemented yet without CUDA.");
}
#endif  // HAVE_CUDA

SQLTypeInfo AggQuantileOp::getOutputType() const {
  // NOTE: median is a floating-pt value to properly handle the case
  // where there is an even number of values to compute the median
  return getFltEquivType(AggOp::getOutputType());
}

const XformOp::EvalResult AggQuantileOp::_evaluate(
    const std::string& evaluatorName,
    CudaMappedBuffers* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
  try {
    CHECK_EQ(depoutputs_.size(), 1);
    const auto itr = depoutputs_.begin();
    return {true, Evaluator::create(this, dependencyResults, itr->second, props_)};
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) +
                     ": Got an error during operator evaluation: " + err.what());
  }
  return {true, nullptr};
}

decltype(AggQuantileOp::Props::num_quantiles)
AggQuantileOp::Props::getNumQuantilesFromJSONObj(const rapidjson::Value& json) {
  CHECK(json.IsObject());

  auto optypeitr = json.FindMember("type");
  CHECK(optypeitr != json.MemberEnd());
  CHECK(optypeitr->value.IsString());
  const auto whichOp =
      static_cast<OpType>(convertStringToOpTypeEnum(optypeitr->value.GetString()));
  CHECK(whichOp == OpType::QUANTILE || whichOp == OpType::MEDIAN) << whichOp;

  unsigned int num_quantiles = 2;
  const auto itr = json.FindMember("numQuantiles");
  if (whichOp == OpType::MEDIAN) {
    if (itr != json.MemberEnd()) {
      throw std::runtime_error(
          "The median aggregator operator " + RapidJSONUtils::getObjAsString(json) +
          " must not contain a \"numQuantiles\" property. That is reserved for "
          "quantile "
          "operators. The number of quantiles for a median is always 2, so there's no "
          "need to "
          "declare \"numQuantiles\".");
    }
  } else {
    if (itr == json.MemberEnd() || !itr->value.IsUint()) {
      throw std::runtime_error("The quantile aggregator operator " +
                               RapidJSONUtils::getObjAsString(json) +
                               " must contain a \"numQuantiles\" property and it must be "
                               "an integer between 1 and 1000.");
    }

    num_quantiles = itr->value.GetUint();
    if (num_quantiles < 1 || num_quantiles > 1000) {
      throw std::runtime_error(
          "The quantile aggregator operator " + RapidJSONUtils::getObjAsString(json) +
          " must contain a \"numQuantiles\" property and it must be an "
          "integer between 1 and 1000.");
    }
  }

  return static_cast<uint16_t>(num_quantiles);
}

decltype(AggQuantileOp::Props::include_extrema)
AggQuantileOp::Props::getIncludeExtremaFromJSONObj(const rapidjson::Value& json) {
  CHECK(json.IsObject());

  auto optypeitr = json.FindMember("type");
  CHECK(optypeitr != json.MemberEnd());
  CHECK(optypeitr->value.IsString());
  const auto whichOp =
      static_cast<OpType>(convertStringToOpTypeEnum(optypeitr->value.GetString()));
  CHECK(whichOp == OpType::QUANTILE || whichOp == OpType::MEDIAN) << whichOp;

  bool include_extrema = defaultIncludeExtrema();
  const auto itr = json.FindMember("includeExtrema");
  if (json.FindMember("includeExtrema") != json.MemberEnd()) {
    if (whichOp == OpType::MEDIAN) {
      throw std::runtime_error(
          "The \"includeExtrema\" property for the median aggregator operator is "
          "reserverd for quantile operators. For "
          "median operators, the extrema is not calculated.");
    }
    if (!itr->value.IsBool()) {
      throw std::runtime_error(
          "The \"includeExtrema\" property for the quantile aggregator operator " +
          RapidJSONUtils::getObjAsString(json) + " must be a boolean.");
    }
    include_extrema = itr->value.GetBool();
  }
  return include_extrema;
}

void AggQuantileOp::Props::serialize(std::stringstream& ss) const {
  AggDistinctHistogramOp::Props::serialize(ss);
  ss << " " << num_quantiles << " " << include_extrema;
}

std::vector<AnyDataType> AggQuantileOp::Props::deserialize(std::istringstream& ss) {
  AggDistinctHistogramOp::Props::deserialize(ss);
  decltype(num_quantiles) num_quantiles;
  decltype(include_extrema) include_extrema;
  ss >> num_quantiles;
  ss >> include_extrema;
  return {AnyDataType(QueryDataType::UINT, static_cast<unsigned int>(num_quantiles)),
          AnyDataType(QueryDataType::BOOL, include_extrema)};
}

void AggQuantileOp::serializePropsFromJSONObj(std::stringstream& ss,
                                              const rapidjson::Value& json) {
  Props props(json);
  props.serialize(ss);
}

/******************** TOPK/BOTTOMK evaluation *********************/
#ifndef HAVE_CUDA
// TODO(croot): support thrust-based op evaluation without CUDA
void AggTopBottomKOp::Evaluator::runOpFromDepResults(
    const OpEvaluatorShPtr& distinct_histogram_op) {
  THROW_RUNTIME_EX("TopK/BottomK op is not implemented yet without CUDA.");
}
#endif  // HAVE_CUDA

OpEvaluatorShPtr AggTopBottomKOp::Evaluator::mergeEvaluators(
    std::vector<OpEvaluatorShPtr>& evaluator_data) {
  THROW_RUNTIME_EX("TopK/BottomK merging is to be implemented.");
  return nullptr;
}

void AggTopBottomKOp::Evaluator::validateData(const AggDataList& data) {
  checkSingleValueResults(data);
  CHECK(data[0]->isVector());
}

void AggTopBottomKOp::Evaluator::initWithEmptyData() {
  results_ = {std::make_shared<AnyDataType>(std::vector<int>())};
}

void AggTopBottomKOp::_validateInputs() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  validateNumOrDictEncodedStrInput(inDataPtr, _inputs, this);
}

const XformOp::EvalResult AggTopBottomKOp::_evaluate(
    const std::string& evaluatorName,
    CudaMappedBuffers* mappedBuffers,
    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  try {
    auto distinct_hist_itr = dependencyResults.find(
        depoutputs.at(XformOp::serializeOpType(OpType::DISTINCT_HISTOGRAM)));
    CHECK(distinct_hist_itr != dependencyResults.end());

    CHECK(distinct_hist_itr->second);
    const auto& distinct_results = distinct_hist_itr->second->getResults();
    AggDistinctHistogramOp::Evaluator::validateData(distinct_results);

    return evaluateThrustOperatorFromDepResults(this,
                                                _prntXform.lock(),
                                                _inputs,
                                                getCudaMgr(),
                                                getRenderContext(),
                                                evaluatorName,
                                                false,
                                                distinct_hist_itr->second,
                                                asc_,
                                                k_);
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) +
                     ": Got an error during operator evaluation: " + err.what());
  }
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
XformOp::DepOpDefsMap AggAvgOp::buildDependencyOutputs(
    const CudaMappedBuffers::InputInfo& inputInfo) {
  DepOpDefsMap rtn = {{XformOp::serializeOpType(OpType::COUNT_VALID), "cntval"},
                      {XformOp::serializeOpType(OpType::SUM), "sumval"}};
  if (!inputInfo.typeInfo.get_notnull()) {
    rtn.insert({XformOp::serializeOpType(OpType::COUNT_MISSING), "nullcntval"});
  }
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
  CHECK_EQ(args.size(), 0);
  if (!opType || op == OpType::COUNT_VALID) {
    auto output = depoutputs.at(XformOp::serializeOpType(OpType::COUNT_VALID));
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(std::piecewise_construct,
                            std::forward_as_tuple(output),
                            std::forward_as_tuple(new AggValidOp(
                                _prntXform.lock(), getInputInfo(), _visitedInputs)));
    }
  }

  if (!opType || op == OpType::COUNT_MISSING) {
    auto output_itr = depoutputs.find(XformOp::serializeOpType(OpType::COUNT_MISSING));
    if (output_itr != depoutputs.end()) {
      if (_dependentOps.find(output_itr->second) == _dependentOps.end()) {
        _dependentOps.emplace(std::piecewise_construct,
                              std::forward_as_tuple(output_itr->second),
                              std::forward_as_tuple(new AggMissingOp(
                                  _prntXform.lock(), getInputInfo(), _visitedInputs)));
      }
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
  CHECK_EQ(args.size(), 0);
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
    const CudaMappedBuffers::InputInfo& inputInfo) {
  DepOpDefsMap rtn = {{XformOp::serializeOpType(OpType::COUNT_VALID), "cntval"},
                      {XformOp::serializeOpType(OpType::SQDIFFSUM), "sqdiffsumval"}};
  if (!inputInfo.typeInfo.get_notnull()) {
    rtn.insert({XformOp::serializeOpType(OpType::COUNT_MISSING), "nullcntval"});
  }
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
  CHECK_EQ(args.size(), 0);
  if (!opType || op == OpType::COUNT_VALID) {
    const auto& output = depoutputs.at(XformOp::serializeOpType(OpType::COUNT_VALID));
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(std::piecewise_construct,
                            std::forward_as_tuple(output),
                            std::forward_as_tuple(new AggValidOp(
                                _prntXform.lock(), getInputInfo(), _visitedInputs)));
    }
  }

  if (!opType || op == OpType::COUNT_MISSING) {
    auto output_itr = depoutputs.find(XformOp::serializeOpType(OpType::COUNT_MISSING));
    if (output_itr != depoutputs.end()) {
      if (_dependentOps.find(output_itr->second) == _dependentOps.end()) {
        _dependentOps.emplace(std::piecewise_construct,
                              std::forward_as_tuple(output_itr->second),
                              std::forward_as_tuple(new AggMissingOp(
                                  _prntXform.lock(), getInputInfo(), _visitedInputs)));
      }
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
  CHECK_EQ(args.size(), 0);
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
  CHECK_EQ(args.size(), 0);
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
    const CudaMappedBuffers::InputInfo& inputinfo,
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
    const CudaMappedBuffers::InputInfo& inputinfo,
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
    const CudaMappedBuffers::InputInfo& inputinfo,
    std::shared_ptr<std::unordered_set<std::string>>& visitedInputs,
    const rapidjson::Value& json)
    : AggQuantileOp(prntXform,
                    inputinfo,
                    visitedInputs,
                    Props::getNumQuantilesFromJSONObj(json),
                    Props::getIncludeExtremaFromJSONObj(json),
                    AggDistinctHistogramOp::Props::getApproximateFromJSONObj(json),
                    AggDistinctHistogramOp::Props::getNumBinsFromJSONObj(json)) {}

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
    CHECK_EQ(args.size(), 2);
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
  CHECK_EQ(args.size(), 0);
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
