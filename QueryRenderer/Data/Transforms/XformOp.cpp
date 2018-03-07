#include "XformOp.h"
#include "BaseXform.h"
#include "../Utils.h"
#include "../../QueryRendererContext.h"

#ifdef HAVE_CUDA
#include "../../Utils/CudaUtils.h"
#endif  // HAVE_CUDA

#include <QueryEngine/Execute.h>
#include <boost/algorithm/string/join.hpp>

namespace QueryRenderer {

using ::Rendering::GL::Resources::GLBufferAttrType;
using ::Rendering::GL::Resources::GLBufferLayoutShPtr;
using ::Rendering::GL::Resources::GLLayoutManagerBuffer;

void XformOp::validateNumericGLType(const QueryDataTableShPtr& inDataPtr,
                                    const CudaMappedBuffers::InputMap& inputs,
                                    const XformOp* currop) {
  for (const auto& inputinfo : inputs) {
    const auto attrType = inDataPtr->getAttributeGLType(inputinfo.attrName);
    RUNTIME_EX_ASSERT(attrType == GLBufferAttrType::UINT || attrType == GLBufferAttrType::INT ||
                          attrType == GLBufferAttrType::FLOAT || attrType == GLBufferAttrType::DOUBLE ||
                          attrType == GLBufferAttrType::UINT64 || attrType == GLBufferAttrType::INT64,
                      "Input \"" + inputinfo.attrName + "\" is of type " +
                          ::Rendering::GL::Resources::to_string(attrType) +
                          ". Only numeric types are currently supported as generic gl inputs for "
                          "transform operator " +
                          to_string(currop->getOpType()) + ".");
  }
}

XformOp::XformOp(const XformShPtr& prntXform, const CudaMappedBuffers::InputMap& inputs, const bool isVectorOp)
    : _prntXform(prntXform), _inputs(inputs), _cachedResult({false, nullptr}), _dirty(true), _isVector(isVectorOp) {}

XformOp::XformOp(const XformShPtr& prntXform,
                 const std::string& inputAttrName,
                 const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout,
                 const bool isVectorOp)
    : _prntXform(prntXform), _cachedResult({false, nullptr}), _dirty(true), _isVector(isVectorOp) {
  _inputs.emplace(inputAttrName, dataLayout);
}

XformOp::XformOp(const XformShPtr& prntXform,
                 const std::vector<std::string>& inputAttrNames,
                 const std::vector<::Rendering::GL::Resources::GLBufferLayoutShPtr>& dataLayouts,
                 const bool isVectorOp)
    : _prntXform(prntXform), _cachedResult({false, nullptr}), _dirty(true), _isVector(isVectorOp) {
  CHECK_EQ(inputAttrNames.size(), dataLayouts.size());
  for (size_t i = 0; i < inputAttrNames.size(); ++i) {
    _inputs.emplace(inputAttrNames[i], dataLayouts[i]);
  }
}

std::unordered_set<std::string> XformOp::getInputAttrNames() const {
  std::unordered_set<std::string> rtn;
  std::transform(
      _inputs.begin(), _inputs.end(), std::inserter(rtn, rtn.end()), [](const auto& input) { return input.attrName; });
  return rtn;
}

XformOp::operator std::string() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  return "{source: \"" + prntXform->getSourceDataTableName() + "\", inputs: [" +
         boost::algorithm::join(getInputAttrNames(), ", ") + "], operator: " + getOpTypeAsStr() + "}";
}

void XformOp::_validateInputs() const {
  // Defaults to checking basic numeric input types
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  auto dataPtr = std::dynamic_pointer_cast<BaseQueryDataTableSQLJSON>(inDataPtr);
  if (dataPtr) {
    for (const auto& inputinfo : _inputs) {
      auto querydatalayout = getDataLayoutForAttribute(inDataPtr, inputinfo.attrName);
      CHECK(querydatalayout);
      const auto& typeinfo = querydatalayout->getAttrSQLTypeInfo(inputinfo.attrName);
      RUNTIME_EX_ASSERT(typeinfo.is_number(),
                        "Input \"" + inputinfo.attrName + "\" is of type " + typeinfo.get_type_name() +
                            ". Only numeric types are currently supported as inputs for aggregate transform operator " +
                            to_string(getOpType()) + ".");
    }
  } else {
    validateNumericGLType(inDataPtr, _inputs, this);
  }
}

template <>
XformOp::TypedArrayResult<std::string> XformOp::evaluateVector<std::string>(const std::string& evaluatorName,
                                                                            CudaMappedBuffers* mappedBuffers) {
  RUNTIME_EX_ASSERT(_isVector,
                    std::string(*this) + ": Cannot evaluate to a vector. This op results in singular value.");

  const auto typeinfo = getOutputType();
  RUNTIME_EX_ASSERT(
      typeinfo.is_string() && typeinfo.get_compression() == kENCODING_DICT,
      std::string(*this) +
          ": Cannot evaluate operator to a vector of strings. The output is not a dict-encoded string. It is a " +
          typeinfo.get_type_name() + ". Only dict-encoded strings are supported for evaluating to string.");

  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);
  auto inDataPtr = prntXform->getInputDataTable();
  CHECK(inDataPtr);
  auto sqlDataTable = dynamic_cast<BaseQueryDataTableSQLJSON*>(inDataPtr.get());
  CHECK(sqlDataTable) << std::string(*this) << ": invalid input table";
  RUNTIME_EX_ASSERT(_inputs.size() == 1,
                    std::string(*this) +
                        ": Cannot evaluate operator to a vector of strings. The output has multiple inputs. Only "
                        "outputs with a single input can currently be evaluated to a vector of strings.");

  const auto itr = _inputs.begin();
  auto layout = getDataLayoutForAttribute(inDataPtr, itr->attrName);
  CHECK(layout) << std::string(*this) << ": Layout can't be found for: " << itr->attrName << " in table "
                << sqlDataTable->getName();

  auto evalResult = evaluate(evaluatorName, mappedBuffers);
  if (!evalResult.eval_finished) {
    return {false, std::vector<std::string>()};
  }
  auto dataResults = evalResult.getDataResults();
  CHECK_EQ(dataResults.size(), 1);
  CHECK(dataResults[0]);
  CHECK(dataResults[0]->isVector());
  auto ids = dataResults[0]->getVectorVal<int>();

  const auto executor = prntXform->_ctx->getExecutor();
  CHECK(executor);

  return {evalResult.eval_finished,
          executor->getStringsFromIds(
              itr->attrName, ids, layout.get(), sqlDataTable->getResultRows(), sqlDataTable->getRowSetMemoryOwner())};
}

const XformOp::EvalResult XformOp::evaluate(const std::string& evaluatorName, CudaMappedBuffers* mappedBuffers) {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform);

  std::shared_ptr<CudaMappedBuffers> myMappedBuffers;
  CudaMappedBuffers* myMappedBuffersPtr = mappedBuffers;
  if (!myMappedBuffersPtr) {
    myMappedBuffers.reset(
        new CudaMappedBuffers(prntXform->_ctx->getCudaMgr(), prntXform->_ctx->getRootGpuCache().get()));
    myMappedBuffersPtr = myMappedBuffers.get();
  }

  return evaluateInternal(evaluatorName, myMappedBuffersPtr);
}

const CudaMgr_Namespace::CudaMgr* XformOp::getCudaMgr() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform && prntXform->_ctx);
  return prntXform->_ctx->getCudaMgr();
}

const QueryRendererContext* XformOp::getRenderContext() const {
  const auto prntXform = _prntXform.lock();
  CHECK(prntXform && prntXform->_ctx);
  return prntXform->_ctx.get();
}

QueryRendererContext* XformOp::getRenderContext() {
  return const_cast<QueryRendererContext*>(static_cast<const XformOp&>(*this).getRenderContext());
}

const XformOp::EvalResult XformOp::evaluateInternal(const std::string& evaluatorName,
                                                    CudaMappedBuffers* mapped_buffers) {
  if (_dirty) {
    EvaluatedDepOpMap dependentVals;
    auto depInfoPtr = _getDependencyOps();

    _dirty = false;

    auto& eval_finished = _cachedResult.eval_finished;
    eval_finished = true;
    if (depInfoPtr) {
      for (auto& item : *depInfoPtr) {
        auto evalInfo = item.second->evaluateInternal(evaluatorName, mapped_buffers);
        eval_finished = eval_finished && evalInfo.eval_finished;

        if (eval_finished) {
          auto insert = dependentVals.insert({item.first, evalInfo.op_eval_ptr});
          CHECK(insert.second);
        }
      }
    }

    if (!eval_finished) {
      return {eval_finished, nullptr};
    }

    _cachedResult = _evaluate(evaluatorName, mapped_buffers, dependentVals);
  }

  return _cachedResult;
}

XformOpShPtr XformOp::getDependency(const std::string& depInputAttr, const OpType depOpType) const {
  auto depoutputs = _getDepOpDefsMap();
  RUNTIME_EX_ASSERT(depoutputs, "The operator: " + std::string(*this) + " does not support a dependencies");

  RUNTIME_EX_ASSERT(_isValidDepInput(depInputAttr),
                    "The operator: " + std::string(*this) + " does not support a dependency with input name: \"" +
                        depInputAttr + "\".");

  auto attritr = depoutputs->find(depOpType);
  RUNTIME_EX_ASSERT(
      attritr != depoutputs->end(),
      "The operator: " + std::string(*this) + " does not support a dependency of type: " + to_string(depOpType) + ".");

  auto opmap = _getDependencyOps(&depOpType);
  CHECK(opmap) << "Ops with dependencies need this defined";
  return opmap->at(attritr->second);
}

void XformOp::setDirty() {
  _dirty = true;

  bool cleanup = false;
  for (auto& item : _dependents) {
    auto ptr = item.second.lock();
    if (ptr) {
      ptr->setDirty();
    } else {
      cleanup = true;
    }
  }
  if (cleanup) {
    _cleanupDependents();
  }
}

void XformOp::clearCacheWithoutPropagatingDirtyFlag() {
  // NOTE: we're not propagating the dirty flag here to this op's dependents
  // This needs to be called in the specific instance where this data isn't
  // necessary anymore, but a dependent's data is.
  // A node is deemed unnecessary if all it's dependent nodes are not dirty.
  // This is used to clean up memory in cases where an op node is hanging onto a lot
  // of data that a user isn't directly using (such as AggDistinctHistogramOp, which
  // is a hidden op)
  // TODO(croot): should we really be doing this? Or should we still hang onto the
  // memory? There could be cases where haning onto it might be useful, but I've
  // yet to see a compelling case, tho going to a proper reactive dataflow representation
  // may change that.
  if (!_cachedResult.eval_finished) {
    return;
  }

  for (auto& item : _dependents) {
    auto ptr = item.second.lock();
    if (ptr && (ptr->_dirty || !ptr->_cachedResult.eval_finished)) {
      return;
    }
  }
  _cachedResult.reset();
  _dirty = true;
}

void XformOp::setDependent(const XformOpWkPtr& op) {
  auto opptr = op.lock();
  if (opptr) {
    _dependents.insert({opptr.get(), opptr});
  }

  _cleanupDependents();
}

void XformOp::_cleanupDependents() {
  auto itr = _dependents.begin();
  while (itr != _dependents.end()) {
    if (itr->second.expired()) {
      itr = _dependents.erase(itr);
    } else {
      ++itr;
    }
  }
}

}  // namespace QueryRenderer
