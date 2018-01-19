#include "AggXformOp.h"
#include "BaseXform.h"
#include "../../QueryRendererContext.h"
#include "../Utils.h"

#ifdef HAVE_CUDA
#include "../../Utils/CudaUtils.h"
#include "thrust/QueryDataThrustAggregator.h"
#endif  // HAVE_CUDA

#include <CudaMgr/CudaMgr.h>
#include <boost/algorithm/string.hpp>
#include <Shared/thread_count.h>

using ::Rendering::GL::Resources::GLBufferAttrType;

namespace QueryRenderer {

using ::Rendering::GL::Resources::GLBufferLayoutShPtr;
using ::Rendering::GL::Resources::GLBufferLayoutType;

namespace {

void validateDataLayoutForThrust(const AggOp* currOp,
                                 const std::string& attr,
                                 const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout) {
  CHECK(currOp && dataLayout && dataLayout->hasAttribute(attr));

  switch (dataLayout->getLayoutType()) {
    case GLBufferLayoutType::INTERLEAVED: {
      auto& attrinfo = dataLayout->getAttributeInfo(attr);
      auto stride = static_cast<int>(dataLayout->getNumBytesPerItem());
      auto bytesz = attrinfo.typeInfo->numBytes();

      if (attrinfo.offset % bytesz != 0) {
        throw std::runtime_error("An invalid alignment of the data buffer containing the attribute \"" + attr +
                                 "\" exists. The attribute's GL type is: " + std::string(*attrinfo.typeInfo) +
                                 " which has a byte size of " + std::to_string(bytesz) +
                                 " which does not align with its offset " + std::to_string(attrinfo.offset) +
                                 " in the buffer. The offset must be divisible by the attribute's byte size.");
      }

      if (stride % bytesz != 0) {
        throw std::runtime_error("An invalid alignment of the data buffer containing the attribute \"" + attr +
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
                "An invalid alignment of the data buffer containing the attribute \"" + attr +
                "\" exists. The attribute's GL type is: " + std::string(*attrinfo.typeInfo) +
                " which has a byte size of " + std::to_string(bytesz) + " but it does not align with the attribute \"" +
                info.name + "\" which has an offset of " + std::to_string(info.offset) +
                " and a component byte size of " + std::to_string(info.typeInfo->numComponentBytes()) +
                " in the buffer. The offset must be divisible by the attribute's byte size.");
          }
        } else if (bytediff < bytesz) {
          CHECK_EQ((bytesz < numbytes ? numbytes % bytesz : bytesz % numbytes), 0)
              << "Invalid layout: " << attrinfo.name << ": " << std::string(*attrinfo.typeInfo) << ", " << info.name
              << ": " << std::string(*info.typeInfo);
        }

        startoffset += ((info.offset + numbytes - startoffset) / bytesz) * bytesz;
      }

      if (startoffset != stride) {
        std::vector<std::string> attrs;
        for (int i = 0; i < dataLayout->numAttributes(); ++i) {
          auto info = (*dataLayout)[i];
          attrs.push_back(info.name);
        }
        CHECK(false) << "Invalid layout: " << attrinfo.name << ": " << std::string(*attrinfo.typeInfo) << ", "
                     << ::boost::algorithm::join(attrs, ", ");
      }
    } break;
    case GLBufferLayoutType::SEQUENTIAL:
    case GLBufferLayoutType::CUSTOM:
      throw std::runtime_error("Data layouts of type " + to_string(dataLayout->getLayoutType()) +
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
      const auto& typeinfo = querydatalayout->getAttrSQLTypeInfo(inputinfo.attrName);
      RUNTIME_EX_ASSERT(typeinfo.is_number() || (typeinfo.is_string() && typeinfo.get_compression() == kENCODING_DICT),
                        "Input \"" + inputinfo.attrName + "\" is of type " + typeinfo.get_type_name() +
                            ". Only numeric types and dict-encoded strings are currently supported as inputs for "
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
    case 2:
    case 4:
      return SQLTypeInfo(kFLOAT, type.get_notnull());
    case 8:
      return SQLTypeInfo(kDOUBLE, type.get_notnull());
  }
  CHECK(false) << "Cannot determine floating-pt equivalent type for sql type " << type.get_type_name()
               << " of size: " << type.get_size();
  return SQLTypeInfo();
}

#ifdef HAVE_CUDA
template <typename EvaluatorType, typename... Targs>
const XformOp::EvalResult evaluateOperator(AggOp* agg_op,
                                           const XformShPtr& prntXform,
                                           const CudaMappedBuffers::InputMap& inputs,
                                           const CudaMgr_Namespace::CudaMgr* cudamgr,
                                           QueryRendererContext* ctx,
                                           const std::string& evaluatorName,
                                           CudaMappedBuffers* mappedBuffers,
                                           const XformOp::EvaluatedDepOpMap& dependencyResults,
                                           const bool mustHaveData,
                                           Targs&&... Fargs) {
  CHECK_EQ(inputs.size(), 1);
  const auto inputitr = inputs.begin();
  OpEvaluatorShPtr op_eval;
  bool eval_finished = true;
  const auto is_distrib_render = ctx->isLeafRender() || ctx->isAggregatorRender();
  if (is_distrib_render &&
      ctx->hasAggData(
          evaluatorName, prntXform->getSourceDataTableName(), inputitr->attrName, agg_op->getOpType(), false)) {
    auto data = ctx->getAggData(
        evaluatorName, prntXform->getSourceDataTableName(), inputitr->attrName, agg_op->getOpType(), false);
    op_eval = thrust::ThrustOpEvaluator::createEvaluatorFromData<EvaluatorType>(data);
  } else {
    auto bufferInfo = mappedBuffers->getCudaBuffersForInputs(prntXform->getInputDataTable(), inputs);
    if (bufferInfo.size()) {
      CHECK_EQ(bufferInfo.size(), 1);
      auto itr = bufferInfo.begin();
      if (itr->bufferDataMap.size()) {
        auto createfunc = std::bind(thrust::ThrustOpEvaluator::createEvaluator<EvaluatorType, Targs...>,
                                    std::placeholders::_1,
                                    std::placeholders::_2,
                                    std::placeholders::_3,
                                    std::placeholders::_4,
                                    itr->attrName,
                                    itr->dataLayout,
                                    std::forward<Targs>(Fargs)...);
        auto& cudaCtxVector = cudamgr->getDeviceContexts();
        auto dowork = [&cudaCtxVector, &createfunc](const auto& gpuitem) {
          CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cudaCtxVector[gpuitem.first]), gpuitem.first);
          return createfunc(
              gpuitem.second.thrustDataPtr, gpuitem.second.numbytes, gpuitem.second.buf, gpuitem.second.invalidKey);
        };
        if (itr->bufferDataMap.size() > 1) {
          const auto numThreads = itr->bufferDataMap.size();
          CHECK_LE(numThreads, cpu_threads());
          std::vector<std::future<OpEvaluatorShPtr>> perGpuThreads;
          for (auto& item : itr->bufferDataMap) {
            perGpuThreads.push_back(std::async(std::launch::async, dowork, item));
          }
          for (auto& perGpuThread : perGpuThreads) {
            perGpuThread.wait();
          }
          op_eval = EvaluatorType::mergeThreads(perGpuThreads);
        } else {
          op_eval = dowork(*(itr->bufferDataMap.begin()));
        }
      } else if (!mustHaveData) {
        op_eval = thrust::ThrustOpEvaluator::createEmptyEvaluator<EvaluatorType>();
      } else {
        throw std::runtime_error("There is no data from which to calculate the " + to_string(agg_op->getOpType()) +
                                 " operator. Data is required.");
      }

      if (is_distrib_render) {
        ctx->setAggData(evaluatorName,
                        prntXform->getSourceDataTableName(),
                        itr->attrName,
                        agg_op->getOpType(),
                        op_eval->getResult(),
                        true);
        eval_finished = ctx->isAggregatorRender();
      }
    } else {
      CHECK(is_distrib_render);
      eval_finished = false;
    }
  }
  return {eval_finished, op_eval};
}
#endif  // HAVE_CUDA

}  // namespace

SQLTypeInfo AggOp::getOutputType() const {
  CHECK(_prntXform);
  auto inDataPtr = _prntXform->getInputDataTable();
  CHECK(inDataPtr);
  CHECK_EQ(_inputs.size(), 1);
  const auto itr = _inputs.begin();
  auto layout = getDataLayoutForAttribute(inDataPtr, itr->attrName);
  if (layout) {
    return layout->getAttrSQLTypeInfo(itr->attrName);
  }
  return QueryDataLayout::render_type_to_sql_type(inDataPtr->getAttributeGLType(itr->attrName));
}

GLBufferAttrType AggOp::getOutputGLType() const {
  CHECK(_prntXform);
  auto inDataPtr = _prntXform->getInputDataTable();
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
void AggCountOp::_validateInputs() const {
  CHECK(_prntXform);
  auto inDataPtr = _prntXform->getInputDataTable();
  CHECK(inDataPtr);
  validateNumOrDictEncodedStrInput(inDataPtr, _inputs, this);
}

const XformOp::EvalResult AggCountOp::_evaluate(const std::string& evaluatorName,
                                                CudaMappedBuffers* mappedBuffers,
                                                const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  try {
    return evaluateOperator<thrust::ColCount>(this,
                                              _prntXform,
                                              _inputs,
                                              getCudaMgr(),
                                              getRenderContext(),
                                              evaluatorName,
                                              mappedBuffers,
                                              dependencyResults,
                                              false);
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
  return {true, AnyDataType(QueryDataType::INT, 0)};
#endif  // HAVE_CUDA
}

/*********************** VALID evaluation ***********************/
void AggValidOp::_validateInputs() const {
  CHECK(_prntXform);
  auto inDataPtr = _prntXform->getInputDataTable();
  CHECK(inDataPtr);
  validateNumOrDictEncodedStrInput(inDataPtr, _inputs, this);
}

const XformOp::EvalResult AggValidOp::_evaluate(const std::string& evaluatorName,
                                                CudaMappedBuffers* mappedBuffers,
                                                const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  try {
    return evaluateOperator<thrust::ColValid>(this,
                                              _prntXform,
                                              _inputs,
                                              getCudaMgr(),
                                              getRenderContext(),
                                              evaluatorName,
                                              mappedBuffers,
                                              dependencyResults,
                                              false);
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
  return {true, AnyDataType(QueryDataType::INT, 0)};
#endif  // HAVE_CUDA
}

/*********************** MISSING evaluation ***********************/
void AggMissingOp::_validateInputs() const {
  CHECK(_prntXform);
  auto inDataPtr = _prntXform->getInputDataTable();
  CHECK(inDataPtr);
  validateNumOrDictEncodedStrInput(inDataPtr, _inputs, this);
}

const XformOp::EvalResult AggMissingOp::_evaluate(const std::string& evaluatorName,
                                                  CudaMappedBuffers* mappedBuffers,
                                                  const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  try {
    return evaluateOperator<thrust::ColMissing>(this,
                                                _prntXform,
                                                _inputs,
                                                getCudaMgr(),
                                                getRenderContext(),
                                                evaluatorName,
                                                mappedBuffers,
                                                dependencyResults,
                                                false);
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
  return {true, AnyDataType(QueryDataType::INT, 0)};
#endif  // HAVE_CUDA
}

/*********************** MIN evaluation ***********************/
const XformOp::EvalResult AggMinOp::_evaluate(const std::string& evaluatorName,
                                              CudaMappedBuffers* mappedBuffers,
                                              const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  try {
    return evaluateOperator<thrust::ColMin>(this,
                                            _prntXform,
                                            _inputs,
                                            getCudaMgr(),
                                            getRenderContext(),
                                            evaluatorName,
                                            mappedBuffers,
                                            dependencyResults,
                                            true);
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
  return {true, AnyDataType(QueryDataType::INT, 0)};
#endif  // HAVE_CUDA
}

/*********************** MAX evaluation ***********************/
const XformOp::EvalResult AggMaxOp::_evaluate(const std::string& evaluatorName,
                                              CudaMappedBuffers* mappedBuffers,
                                              const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  try {
    return evaluateOperator<thrust::ColMax>(this,
                                            _prntXform,
                                            _inputs,
                                            getCudaMgr(),
                                            getRenderContext(),
                                            evaluatorName,
                                            mappedBuffers,
                                            dependencyResults,
                                            true);
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
  return {true, AnyDataType(QueryDataType::INT, 0)};
#endif  // HAVE_CUDA
}

/*********************** SUM evaluation ***********************/
const XformOp::EvalResult AggSumOp::_evaluate(const std::string& evaluatorName,
                                              CudaMappedBuffers* mappedBuffers,
                                              const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  try {
    return evaluateOperator<thrust::ColSum>(this,
                                            _prntXform,
                                            _inputs,
                                            getCudaMgr(),
                                            getRenderContext(),
                                            evaluatorName,
                                            mappedBuffers,
                                            dependencyResults,
                                            false);
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
  return {true, AnyDataType(QueryDataType::INT, 0)};
#endif  // HAVE_CUDA
}

/*********************** AVG evaluation ***********************/
namespace {
class AvgOpEvaluator : public OpEvaluator {
 public:
  static OpEvaluatorShPtr createEvaluator(const XformOp::EvaluatedDepOpMap& dependencyResults,
                                          const std::string& countattr,
                                          const std::string& sumattr) {
    std::shared_ptr<AvgOpEvaluator> op(new AvgOpEvaluator());

    auto cntitr = dependencyResults.find(countattr);
    auto sumitr = dependencyResults.find(sumattr);
    CHECK(cntitr != dependencyResults.end());
    CHECK(sumitr != dependencyResults.end());

    // NOTE: not checking that cntresult/sumresult are defined
    // because the getResult() call does that
    auto cntresult = cntitr->second->getResult();
    auto sumresult = sumitr->second->getResult();

    switch (sumresult->getType()) {
      case QueryDataType::INT:
      case QueryDataType::UINT:
      case QueryDataType::FLOAT: {
        auto denom = cntresult->getVal<float>();
        if (!denom) {
          op->result_.reset(new AnyDataType(QueryDataType::FLOAT, 0.0f));
        } else {
          op->result_.reset(new AnyDataType(QueryDataType::FLOAT, sumresult->getVal<float>() / denom));
        }
      } break;
      case QueryDataType::INT64:
      case QueryDataType::UINT64:
      case QueryDataType::DOUBLE: {
        auto denom = cntresult->getVal<double>();
        if (!denom) {
          op->result_.reset(new AnyDataType(QueryDataType::DOUBLE, 0.0));
        } else {
          op->result_.reset(new AnyDataType(QueryDataType::DOUBLE, sumresult->getVal<double>() / denom));
        }
      } break;
      default:
        throw std::runtime_error("Data of type " + to_string(sumresult->getType()) +
                                 ". Only single-value types are currently supported for calculating averages.");
    }

    return op;
  }

 protected:
  AvgOpEvaluator() : OpEvaluator() {}
};
}  // namespace

SQLTypeInfo AggAvgOp::getOutputType() const {
  return getFltEquivType(AggOp::getOutputType());
}

const XformOp::EvalResult AggAvgOp::_evaluate(const std::string& evaluatorName,
                                              CudaMappedBuffers* mappedBuffers,
                                              const EvaluatedDepOpMap& dependencyResults) {
  try {
    return {
        true,
        AvgOpEvaluator::createEvaluator(dependencyResults, depoutputs.at(OpType::COUNT), depoutputs.at(OpType::SUM))};
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
}

/*********************** SQDIFFSUM evaluation (variance dependency only) ***********************/
SQLTypeInfo AggSqDiffSumOp::getOutputType() const {
  return getFltEquivType(AggOp::getOutputType());
}

const XformOp::EvalResult AggSqDiffSumOp::_evaluate(const std::string& evaluatorName,
                                                    CudaMappedBuffers* mappedBuffers,
                                                    const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  try {
    auto avgitr = dependencyResults.find(depoutputs.at(OpType::AVG));
    CHECK(avgitr != dependencyResults.end());
    return evaluateOperator<thrust::ColSqDiffSum>(this,
                                                  _prntXform,
                                                  _inputs,
                                                  getCudaMgr(),
                                                  getRenderContext(),
                                                  evaluatorName,
                                                  mappedBuffers,
                                                  dependencyResults,
                                                  false,
                                                  avgitr->second);
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
  return {true, AnyDataType(QueryDataType::INT, 0)};
#endif  // HAVE_CUDA
}

/*********************** VARIANCE evaluation ***********************/
namespace {
class VarianceOpEvaluator : public OpEvaluator {
 public:
  static OpEvaluatorShPtr createEvaluator(
      const XformOp::EvaluatedDepOpMap& dependencyResults,
      const std::string& countattr,
      const std::string& sqdiffsumattr,
      const bool is_pop) {  // if true, calculate population variance, otherwise sample variance
    std::shared_ptr<VarianceOpEvaluator> op(new VarianceOpEvaluator());

    auto cntitr = dependencyResults.find(countattr);
    auto sumitr = dependencyResults.find(sqdiffsumattr);
    CHECK(cntitr != dependencyResults.end());
    CHECK(sumitr != dependencyResults.end());

    // NOTE: not checking that cntresult/sumresult are defined
    // because the getResult() call does that
    auto cntresult = cntitr->second->getResult();
    auto sumresult = sumitr->second->getResult();

    switch (sumresult->getType()) {
      case QueryDataType::INT:
      case QueryDataType::UINT:
      case QueryDataType::FLOAT: {
        auto denom = cntresult->getVal<float>();
        float val = 0.0f;
        if (denom > 0) {
          if (!is_pop) {
            denom -= 1;
          }
          val = sumresult->getVal<float>() / denom;
        }
        op->result_.reset(new AnyDataType(QueryDataType::FLOAT, val));
      } break;
      case QueryDataType::INT64:
      case QueryDataType::UINT64:
      case QueryDataType::DOUBLE: {
        auto denom = cntresult->getVal<double>();
        double val = 0.0f;
        if (denom > 0) {
          if (!is_pop) {
            denom -= 1;
          }
          val = sumresult->getVal<double>() / denom;
        }
        op->result_.reset(new AnyDataType(QueryDataType::DOUBLE, val));
      } break;
      default:
        throw std::runtime_error("Data of type " + to_string(sumresult->getType()) +
                                 ". Only floats & doubles are currently supported for calculating variance.");
    }

    return op;
  }

 protected:
  VarianceOpEvaluator() : OpEvaluator() {}
};
}  // namespace

SQLTypeInfo AggVarianceOp::getOutputType() const {
  return getFltEquivType(AggOp::getOutputType());
}

const XformOp::EvalResult AggVarianceOp::_evaluate(const std::string& evaluatorName,
                                                   CudaMappedBuffers* mappedBuffers,
                                                   const EvaluatedDepOpMap& dependencyResults) {
  try {
    return {true,
            VarianceOpEvaluator::createEvaluator(
                dependencyResults, depoutputs.at(OpType::COUNT), depoutputs.at(OpType::SQDIFFSUM), false)};
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
}

/*********************** VARIANCEP evaluation ***********************/
const XformOp::EvalResult AggVariancePOp::_evaluate(const std::string& evaluatorName,
                                                    CudaMappedBuffers* mappedBuffers,
                                                    const EvaluatedDepOpMap& dependencyResults) {
  try {
    return {true,
            VarianceOpEvaluator::createEvaluator(
                dependencyResults, depoutputs.at(OpType::COUNT), depoutputs.at(OpType::SQDIFFSUM), true)};
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
}

/*********************** STDDEV evaluation ***********************/
namespace {
class StdDevOpEvaluator : public OpEvaluator {
 public:
  static OpEvaluatorShPtr createEvaluator(const XformOp* op,
                                          const XformOp::EvaluatedDepOpMap& dependencyResults,
                                          const std::string& varianceattr) {
    std::shared_ptr<StdDevOpEvaluator> evalop(new StdDevOpEvaluator());

    auto varianceitr = dependencyResults.find(varianceattr);
    CHECK(varianceitr != dependencyResults.end());

    // NOTE: not checking that varresult are defined
    // because the getResult() call does that
    auto varresult = varianceitr->second->getResult();

    switch (varresult->getType()) {
      case QueryDataType::FLOAT: {
        float var = varresult->getVal<float>();
        float val = 0.0f;
        LOG_IF(WARNING, var < 0.0) << "Attempting to calculate a stddev with a variance < 0 for operator "
                                   << std::string(*op);
        if (var > 0) {
          val = sqrt(var);
        }
        evalop->result_.reset(new AnyDataType(QueryDataType::FLOAT, val));
      } break;
      case QueryDataType::DOUBLE: {
        double var = varresult->getVal<double>();
        double val = 0.0f;
        LOG_IF(WARNING, var < 0.0) << "Attempting to calculate a stddev with a variance < 0 for operator "
                                   << std::string(*op);
        if (var > 0) {
          val = sqrt(var);
        }
        evalop->result_.reset(new AnyDataType(QueryDataType::DOUBLE, val));
      } break;
      default:
        throw std::runtime_error("Data of type " + to_string(varresult->getType()) +
                                 ". Only floats & doubles are currently supported for calculating standard deviation.");
    }

    return evalop;
  }

 protected:
  StdDevOpEvaluator() : OpEvaluator() {}
};
}  // namespace

SQLTypeInfo AggStdDevOp::getOutputType() const {
  return getFltEquivType(AggOp::getOutputType());
}

const XformOp::EvalResult AggStdDevOp::_evaluate(const std::string& evaluatorName,
                                                 CudaMappedBuffers* mappedBuffers,
                                                 const EvaluatedDepOpMap& dependencyResults) {
  try {
    return {true, StdDevOpEvaluator::createEvaluator(this, dependencyResults, depoutputs.at(OpType::VARIANCE))};
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
}

/*********************** STDDEVP evaluation ***********************/
SQLTypeInfo AggStdDevPOp::getOutputType() const {
  return getFltEquivType(AggOp::getOutputType());
}

const XformOp::EvalResult AggStdDevPOp::_evaluate(const std::string& evaluatorName,
                                                  CudaMappedBuffers* mappedBuffers,
                                                  const EvaluatedDepOpMap& dependencyResults) {
  try {
    return {true, StdDevOpEvaluator::createEvaluator(this, dependencyResults, depoutputs.at(OpType::VARIANCEP))};
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
}

/*********************** DISTINCT evaluation **********************/
void AggDistinctOp::_validateInputs() const {
  CHECK(_prntXform);
  auto inDataPtr = _prntXform->getInputDataTable();
  CHECK(inDataPtr);
  validateNumOrDictEncodedStrInput(inDataPtr, _inputs, this);
}

const XformOp::EvalResult AggDistinctOp::_evaluate(const std::string& evaluatorName,
                                                   CudaMappedBuffers* mappedBuffers,
                                                   const EvaluatedDepOpMap& dependencyResults) {
#ifdef HAVE_CUDA
  try {
    return evaluateOperator<thrust::ColDistinct>(this,
                                                 _prntXform,
                                                 _inputs,
                                                 getCudaMgr(),
                                                 getRenderContext(),
                                                 evaluatorName,
                                                 mappedBuffers,
                                                 dependencyResults,
                                                 false);
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
#else
  CHECK(false) << "Not implemented yet";
  return {true, AnyDataType(QueryDataType::INT, 0)};
#endif  // HAVE_CUDA
}

/********************* COUNTDISTINCT evaluation *********************/
namespace {
class CountDistinctOpEvaluator : public OpEvaluator {
 public:
  static OpEvaluatorShPtr createEvaluator(const XformOp::EvaluatedDepOpMap& dependencyResults,
                                          const std::string& distinctattr) {
    std::shared_ptr<CountDistinctOpEvaluator> evalop(new CountDistinctOpEvaluator());

    auto distinctitr = dependencyResults.find(distinctattr);
    CHECK(distinctitr != dependencyResults.end());

    // NOTE: not checking that varresult are defined
    // because the getResult() call does that
    auto distinctresult = distinctitr->second->getResult();
    CHECK(distinctresult->isVector());

    evalop->result_.reset(new AnyDataType(QueryDataType::UINT, static_cast<unsigned int>(distinctresult->size())));
    return evalop;
  }

 protected:
  CountDistinctOpEvaluator() : OpEvaluator() {}
};
}  // namespace

void AggCountDistinctOp::_validateInputs() const {
  CHECK(_prntXform);
  auto inDataPtr = _prntXform->getInputDataTable();
  CHECK(inDataPtr);
  validateNumOrDictEncodedStrInput(inDataPtr, _inputs, this);
}

const XformOp::EvalResult AggCountDistinctOp::_evaluate(const std::string& evaluatorName,
                                                        CudaMappedBuffers* mappedBuffers,
                                                        const EvaluatedDepOpMap& dependencyResults) {
  try {
    return {true, CountDistinctOpEvaluator::createEvaluator(dependencyResults, depoutputs.at(OpType::DISTINCT))};
  } catch (std::runtime_error& err) {
    THROW_RUNTIME_EX(std::string(*this) + ": Got an error during operator evaluation: " + err.what());
  }
}

/*********************** Operator Dependency Info ***********************/
namespace {

void validateInputDependency(const XformOp* op, const XformOpShPtr& depop) {
  CHECK(depop);
  auto depinfo = op->getRequiredDependencyInfo();
  const auto deptype = depop->getOpType();
  const auto inputs = depop->getInputAttrNames();
  std::for_each(inputs.begin(), inputs.end(), [&depinfo, &deptype](const auto& inputAttr) {
    auto itr = depinfo.find(inputAttr);
    CHECK(itr != depinfo.end());
    auto depitr = itr->second.find(deptype);
    CHECK(depitr != itr->second.end());
  });
}

XformOp::DepOpInfoMap generateInputDependencyInfo(const XformOp* op, const XformOp::DepOpDefsMap& depoutputs) {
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
  auto itr = depoutputs.find(depop->getOpType());
  RUNTIME_EX_ASSERT(itr != depoutputs.end(),
                    "The operator " + std::string(*thisop) + " does not accept a dependency operator of type " +
                        to_string(depop->getOpType()));
  CHECK(dependentOpsMap.insert({itr->second, depop}).second);
}

}  // namespace

/*********************** AVERAGE dependency info ***********************/
const XformOp::DepOpDefsMap AggAvgOp::depoutputs = {{OpType::COUNT, "cntval"}, {OpType::SUM, "sumval"}};

XformOp::DepOpInfoMap AggAvgOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, depoutputs);
}

void AggAvgOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, depoutputs, _dependentOps, op);
}

const XformOp::DepOpMap* AggAvgOp::_getDependencyOps(const OpType* opType) const {
  if (!opType || *opType == OpType::COUNT) {
    auto output = depoutputs.at(OpType::COUNT);
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(
          std::piecewise_construct,
          std::forward_as_tuple(output),
          std::forward_as_tuple(new AggCountOp(_prntXform, getInputAttrName(), getInputAttrLayout(), _visitedInputs)));
    }
  }

  if (!opType || *opType == OpType::SUM) {
    auto output = depoutputs.at(OpType::SUM);
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(
          std::piecewise_construct,
          std::forward_as_tuple(output),
          std::forward_as_tuple(new AggSumOp(_prntXform, getInputAttrName(), getInputAttrLayout(), _visitedInputs)));
    }
  }

  return &_dependentOps;
}

/*********************** SQDIFFSUM dependency info ***********************/
const XformOp::DepOpDefsMap AggSqDiffSumOp::depoutputs = {{OpType::AVG, "avgval"}};

XformOp::DepOpInfoMap AggSqDiffSumOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, depoutputs);
}

void AggSqDiffSumOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, depoutputs, _dependentOps, op);
}

const XformOp::DepOpMap* AggSqDiffSumOp::_getDependencyOps(const OpType* opType) const {
  if (!opType || *opType == OpType::AVG) {
    auto output = depoutputs.at(OpType::AVG);
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(
          std::piecewise_construct,
          std::forward_as_tuple(output),
          std::forward_as_tuple(new AggAvgOp(_prntXform, getInputAttrName(), getInputAttrLayout(), _visitedInputs)));
    }
  }

  return &_dependentOps;
}

/*********************** VARIANCE dependency info ***********************/
const XformOp::DepOpDefsMap AggVarianceOp::depoutputs = {{OpType::COUNT, "cntval"},
                                                         {OpType::SQDIFFSUM, "sqdiffsumval"}};

XformOp::DepOpInfoMap AggVarianceOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, depoutputs);
}

void AggVarianceOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, depoutputs, _dependentOps, op);
}

const XformOp::DepOpMap* AggVarianceOp::_getDependencyOps(const OpType* opType) const {
  if (!opType || *opType == OpType::COUNT) {
    const auto& output = depoutputs.at(OpType::COUNT);
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(
          std::piecewise_construct,
          std::forward_as_tuple(output),
          std::forward_as_tuple(new AggCountOp(_prntXform, getInputAttrName(), getInputAttrLayout(), _visitedInputs)));
    }
  }

  if (!opType || *opType == OpType::SQDIFFSUM) {
    const auto& output = depoutputs.at(OpType::SQDIFFSUM);
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(std::piecewise_construct,
                            std::forward_as_tuple(output),
                            std::forward_as_tuple(new AggSqDiffSumOp(
                                _prntXform, getInputAttrName(), getInputAttrLayout(), _visitedInputs)));
    }
  }

  return &_dependentOps;
}

/*********************** STDDEV dependency info ***********************/
const XformOp::DepOpDefsMap AggStdDevOp::depoutputs = {{OpType::VARIANCE, "varval"}};

XformOp::DepOpInfoMap AggStdDevOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, depoutputs);
}

void AggStdDevOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, depoutputs, _dependentOps, op);
}

const XformOp::DepOpMap* AggStdDevOp::_getDependencyOps(const OpType* opType) const {
  if (!opType || *opType == OpType::VARIANCE) {
    const auto& output = depoutputs.at(OpType::VARIANCE);
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(std::piecewise_construct,
                            std::forward_as_tuple(output),
                            std::forward_as_tuple(new AggVarianceOp(
                                _prntXform, getInputAttrName(), getInputAttrLayout(), _visitedInputs)));
    }
  }
  return &_dependentOps;
}

/*********************** STDDEVP dependency info ***********************/
const XformOp::DepOpDefsMap AggStdDevPOp::depoutputs = {{OpType::VARIANCEP, "varval"}};

XformOp::DepOpInfoMap AggStdDevPOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, depoutputs);
}

void AggStdDevPOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, depoutputs, _dependentOps, op);
}

const XformOp::DepOpMap* AggStdDevPOp::_getDependencyOps(const OpType* opType) const {
  if (!opType || *opType == OpType::VARIANCEP) {
    const auto& output = depoutputs.at(OpType::VARIANCEP);
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(std::piecewise_construct,
                            std::forward_as_tuple(output),
                            std::forward_as_tuple(new AggVariancePOp(
                                _prntXform, getInputAttrName(), getInputAttrLayout(), _visitedInputs)));
    }
  }
  return &_dependentOps;
}

/******************** COUNTDISTINCT dependency info ********************/
const XformOp::DepOpDefsMap AggCountDistinctOp::depoutputs = {{OpType::DISTINCT, "distinctval"}};

XformOp::DepOpInfoMap AggCountDistinctOp::getRequiredDependencyInfo() const {
  return generateInputDependencyInfo(this, depoutputs);
}

void AggCountDistinctOp::setDependency(const XformOpShPtr& op) {
  setInputDependency(this, depoutputs, _dependentOps, op);
}

const XformOp::DepOpMap* AggCountDistinctOp::_getDependencyOps(const OpType* opType) const {
  if (!opType || *opType == OpType::DISTINCT) {
    const auto& output = depoutputs.at(OpType::DISTINCT);
    if (_dependentOps.find(output) == _dependentOps.end()) {
      _dependentOps.emplace(std::piecewise_construct,
                            std::forward_as_tuple(output),
                            std::forward_as_tuple(new AggDistinctOp(
                                _prntXform, getInputAttrName(), getInputAttrLayout(), _visitedInputs)));
    }
  }
  return &_dependentOps;
}

}  // namespace QueryRenderer
