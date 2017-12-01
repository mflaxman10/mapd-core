#include "XformOp.h"
#include "BaseXform.h"
#include "../../QueryRendererContext.h"

#ifdef HAVE_CUDA
#include "../../Utils/CudaUtils.h"
#endif  // HAVE_CUDA

#include <Shared/scope.h>
#include <boost/algorithm/string/join.hpp>

namespace QueryRenderer {

using ::Rendering::GL::Resources::GLBufferLayoutShPtr;
using ::Rendering::GL::Resources::GLLayoutManagerBuffer;

XformOp::CudaMappedBuffers::CudaMappedBuffers(const CudaMgr_Namespace::CudaMgr* cudaMgr, const RootCache* rootCache)
    : _cudaMgr(cudaMgr), _rootCache(rootCache) {
#ifndef HAVE_CUDA
  RUNTIME_EX_ASSERT(false, "Vega Transforms currently not supported without CUDA.");
#endif  // !HAVE_CUDA
  CHECK(cudaMgr);
  CHECK(rootCache);
#ifdef HAVE_CUDA
  CHECK_RENDER_CUDA_ERRORS(cuCtxGetCurrent(&_currCudaCtx), 0);
#endif  // HAVE_CUDA
}

XformOp::CudaMappedBuffers::~CudaMappedBuffers() {
#ifdef HAVE_CUDA
  auto prevrenderer = ::Rendering::GL::GLRenderer::getCurrentThreadRenderer();
  ScopeGuard atexit = [this, &prevrenderer] {
    CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(_currCudaCtx), 0);
    if (prevrenderer) {
      prevrenderer->makeActiveOnCurrentThread();
    } else {
      auto currrenderer = ::Rendering::GL::GLRenderer::getCurrentThreadRenderer();
      if (currrenderer) {
        currrenderer->makeInactive();
      }
    }
  };

  auto& cudaCtxVector = _cudaMgr->getDeviceContexts();
  for (auto& item : mapped_buffers) {
    bool rendereractive = false;
    CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cudaCtxVector[item.first]), item.first);
    for (auto& bufitem : item.second) {
      if (bufitem.second.mapped) {
        if (!rendereractive) {
          auto buf = bufitem.first->getGLBufferPtr();
          auto renderer = buf->getGLRenderer();
          CHECK(renderer);
          renderer->makeActiveOnCurrentThread();
          rendereractive = true;
        }
        bufitem.first->unsetCudaHandleForRenderUse();
      }
    }
  }
#endif  // HAVE_CUDA
}

XformOp::BufferInfoMap XformOp::CudaMappedBuffers::getCudaBuffersForInputs(const QueryDataTableShPtr& inputDataPtr,
                                                                           const InputMap& inputs) {
  BufferInfoMap bufferInputs;
  std::for_each(inputs.begin(), inputs.end(), [this, &bufferInputs, &inputDataPtr](const auto& input) {
    auto bufferMap = inputDataPtr->getAttributeDataBuffers(input.attrName);
    if (bufferMap.size()) {
      for (auto& item : bufferMap) {
        auto buffer = item.second.lock();
        CHECK(buffer);

        // We're only grabbing the query layout buffer here to get at the
        // value of the invalid key.
        // If invalid rows are purged before rendering, this can be removed
        // because we'd be assured that no invalid keys exist.
        // Or if we can settle on a static value for the invalid key and ensure that
        // "key" is used as an internal keyword and can't be used elsewhere,
        // than this can also be removed.
        std::shared_ptr<int64_t> invalidKey;
        auto queryResultBuffer = dynamic_cast<BaseQueryLayoutBuffer*>(buffer.get());
        if (queryResultBuffer) {
          auto queryDataLayoutPtr = queryResultBuffer->getQueryDataLayout();
          if (queryDataLayoutPtr) {
            invalidKey.reset(new int64_t(queryDataLayoutPtr->invalidKey));
          }
        }

#ifdef HAVE_CUDA
        auto gpuId = item.first;
        auto& cudaCtxVector = _cudaMgr->getDeviceContexts();
        const auto startGpuId = _rootCache->getStartGpuId();
        auto gpuIdx = gpuId - startGpuId;
        CudaMappedBuffers::CudaBufMap::iterator itr;
        auto cudaCtx = cudaCtxVector[gpuIdx];
        CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cudaCtx), gpuId);
        if ((itr = mapped_buffers.find(gpuIdx)) == mapped_buffers.end()) {
          auto insert = mapped_buffers.insert({gpuIdx, {{}}});
          CHECK(insert.second);
          itr = insert.first;
        }

        typename decltype(itr->second)::iterator bitr;
        if ((bitr = itr->second.find(buffer)) == itr->second.end()) {
          auto perGpuItr = _rootCache->perGpuData->find(gpuId);
          CHECK(perGpuItr != _rootCache->perGpuData->end());
          (*perGpuItr)->makeActiveOnCurrentThread();
          auto cudaHandle = buffer->getCudaHandleForCudaUse();
          auto insert = itr->second.insert({buffer, cudaHandle});
          CHECK(insert.second);
          bitr = insert.first;
        }

        auto devptr = reinterpret_cast<int8_t*>(bitr->second.handle);
        ::thrust::device_ptr<int8_t> thrustDataPtr = ::thrust::device_pointer_cast(devptr);
        auto glbuffer = bitr->first->getGLBufferPtr();
        CHECK(glbuffer);
        auto gllayoutbuffer = dynamic_cast<GLLayoutManagerBuffer*>(glbuffer.get());
        CHECK(gllayoutbuffer);

        typename BufferInfoMap::iterator bufinItr;
        if ((bufinItr = bufferInputs.find(input.attrName)) == bufferInputs.end()) {
          auto insert = bufferInputs.emplace(input.attrName, input.dataLayout);
          CHECK(insert.second);
          bufinItr = insert.first;
        }

        bufferInputs.modify(
            bufinItr,
            BufferInfo::AddNewBufferData(gpuIdx, thrustDataPtr, bitr->second.numBytes, gllayoutbuffer, invalidKey));
      }
#else
        CHECK(false) << "Vega operator buffer evaluation requires CUDA";
      }
#endif  // HAVE_CUDA
    }
  });
  return bufferInputs;
}

XformOp::XformOp(const XformShPtr& prntXform, const InputMap& inputs)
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
