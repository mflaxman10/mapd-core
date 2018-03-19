#include "XformOp.h"
#include "BaseXform.h"
#include "../../QueryRendererContext.h"

#ifdef HAVE_CUDA
#include "../../Utils/CudaUtils.h"
#endif  // HAVE_CUDA

#include <boost/algorithm/string/join.hpp>

namespace QueryRenderer {

using ::Rendering::GL::Resources::GLBufferLayoutShPtr;
using ::Rendering::GL::Resources::GLLayoutManagerBuffer;

XformOp::XformOp(const XformShPtr& prntXform, const CudaMappedBuffers::InputMap& inputs)
    : _prntXform(prntXform), _inputs(inputs), _dirty(true) {}

XformOp::XformOp(const XformShPtr& prntXform,
                 const std::string& inputAttrName,
                 const ::Rendering::GL::Resources::GLBufferLayoutShPtr& dataLayout)
    : _prntXform(prntXform), _dirty(true) {
  _inputs.emplace(inputAttrName, dataLayout);
}

XformOp::XformOp(const XformShPtr& prntXform,
                 const std::vector<std::string>& inputAttrNames,
                 const std::vector<::Rendering::GL::Resources::GLBufferLayoutShPtr>& dataLayouts)
    : _prntXform(prntXform), _dirty(true) {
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
  CHECK(_prntXform);
  return "{source: \"" + _prntXform->getSourceDataTableName() + "\", inputs: [" +
         boost::algorithm::join(getInputAttrNames(), ", ") + "], operator: " + getOpTypeAsStr() + "}";
}

XformOp::EvalResult XformOp::evaluate(const std::string& evaluatorName, CudaMappedBuffers* mappedBuffers) {
  CHECK(_prntXform);

  std::shared_ptr<CudaMappedBuffers> myMappedBuffers;
  CudaMappedBuffers* myMappedBuffersPtr = mappedBuffers;
  if (!myMappedBuffersPtr) {
    myMappedBuffers.reset(
        new CudaMappedBuffers(_prntXform->_ctx->getCudaMgr(), _prntXform->_ctx->getRootGpuCache().get()));
    myMappedBuffersPtr = myMappedBuffers.get();
  }

  return evaluateInternal(evaluatorName, myMappedBuffersPtr);
}

const CudaMgr_Namespace::CudaMgr* XformOp::getCudaMgr() const {
  CHECK(_prntXform && _prntXform->_ctx);
  return _prntXform->_ctx->getCudaMgr();
}

QueryRendererContext* XformOp::getRenderContext() {
  CHECK(_prntXform && _prntXform->_ctx);
  return _prntXform->_ctx.get();
}

XformOp::EvalResult XformOp::evaluateInternal(const std::string& evaluatorName, CudaMappedBuffers* mapped_buffers) {
  if (_dirty) {
    EvaluatedDepOpMap dependentVals;
    auto depInfoPtr = _getDependencyOps();

    _dirty = false;
    _eval_finished = true;
    if (depInfoPtr) {
      for (auto& item : *depInfoPtr) {
        auto evalInfo = item.second->evaluateInternal(evaluatorName, mapped_buffers);
        _eval_finished = _eval_finished && evalInfo.eval_finished;

        if (_eval_finished) {
          auto insert = dependentVals.insert({item.first, evalInfo.value});
          CHECK(insert.second);
        }
      }
    }

    if (!_eval_finished) {
      return {_eval_finished, _cachedResult};
    }

    auto evalResult = _evaluate(evaluatorName, mapped_buffers, dependentVals);
    _eval_finished = evalResult.eval_finished;
    _cachedResult = evalResult.value;
  }

  return {_eval_finished, _cachedResult};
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
