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

XformOp::CudaMappedBuffers::CudaMappedBuffers(const CudaMgr_Namespace::CudaMgr* cudaMgr) : _cudaMgr(cudaMgr) {
  CHECK(cudaMgr);
#ifdef HAVE_CUDA
  checkCudaErrors(cuCtxGetCurrent(&_currCudaCtx), __FILE__, __LINE__, 0);
#endif  // HAVE_CUDA
}

XformOp::CudaMappedBuffers::~CudaMappedBuffers() {
#ifdef HAVE_CUDA
  auto& cudaCtxVector = _cudaMgr->getDeviceContexts();
  for (auto& item : mapped_buffers) {
    checkCudaErrors(cuCtxSetCurrent(cudaCtxVector[item.first]), __FILE__, __LINE__, item.first);
    for (auto& bufitem : item.second) {
      if (bufitem.second.mapped) {
        bufitem.first->unsetCudaHandleForRenderUse();
      }
    }
  }
  checkCudaErrors(cuCtxSetCurrent(_currCudaCtx), __FILE__, __LINE__, 0);
#endif  // HAVE_CUDA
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
  return "{Inputs: [" + boost::algorithm::join(getInputAttrNames(), ", ") + "], operator: " + getOpTypeAsStr() + "}";
}

AnyDataType XformOp::evaluate(CudaMappedBuffers* mappedBuffers = nullptr) {
  CHECK(_prntXform);

  std::shared_ptr<CudaMappedBuffers> myMappedBuffers;
  CudaMappedBuffers* myMappedBuffersPtr = mappedBuffers;
  if (!myMappedBuffersPtr) {
    myMappedBuffers.reset(new CudaMappedBuffers(_prntXform->_ctx->getCudaMgr()));
    myMappedBuffersPtr = myMappedBuffers.get();
  }

  return evaluateInternal(myMappedBuffersPtr->mapped_buffers);
}

const CudaMgr_Namespace::CudaMgr* XformOp::getCudaMgr() const {
  CHECK(_prntXform && _prntXform->_ctx);
  return _prntXform->_ctx->getCudaMgr();
}

AnyDataType XformOp::evaluateInternal(CudaMappedBuffers::CudaBufMap& mapped_buffers) {
  if (isDirty()) {
    EvaluatedDepOpMap dependentVals;
    auto depInfoPtr = _getDependencyOps();
    if (depInfoPtr) {
      for (auto& item : *depInfoPtr) {
        auto insert = dependentVals.insert({item.first, item.second->evaluateInternal(mapped_buffers)});
        CHECK(insert.second);
      }
    }

    BufferInfoMap bufferInputs;
    auto inputDataPtr = _prntXform->getInputDataTable();
    std::for_each(
        _inputs.begin(), _inputs.end(), [this, &mapped_buffers, &bufferInputs, &inputDataPtr](const auto& input) {
          auto bufferMap = inputDataPtr->getAttributeDataBuffers(input.attrName);
          if (bufferMap.size()) {
            for (auto& item : bufferMap) {
              auto gpuId = item.first;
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
              auto& cudaCtxVector = _prntXform->_ctx->getCudaMgr()->getDeviceContexts();
              auto startGpuId = _prntXform->_ctx->getRootGpuCache()->getStartGpuId();
              auto gpuIdx = gpuId - startGpuId;
              CudaMappedBuffers::CudaBufMap::iterator itr;
              auto cudaCtx = cudaCtxVector[gpuIdx];
              checkCudaErrors(cuCtxSetCurrent(cudaCtx), __FILE__, __LINE__, gpuId);
              if ((itr = mapped_buffers.find(gpuIdx)) == mapped_buffers.end()) {
                auto insert = mapped_buffers.insert({gpuIdx, {{}}});
                CHECK(insert.second);
                itr = insert.first;
              }

              typename decltype(itr->second)::iterator bitr;
              if ((bitr = itr->second.find(buffer)) == itr->second.end()) {
                auto cudaHandle = buffer->getCudaHandleForCudaUse();
                auto insert = itr->second.insert({buffer, cudaHandle});
                CHECK(insert.second);
                bitr = insert.first;
              }

              auto devptr = reinterpret_cast<int8_t*>(bitr->second.handle);
              ::thrust::device_ptr<int8_t> thrustDataPtr = ::thrust::device_pointer_cast(devptr);
              auto glbuffer = bitr->first->getGLBufferPtr();
              auto gllayoutbuffer = dynamic_cast<GLLayoutManagerBuffer*>(glbuffer.get());
              CHECK(gllayoutbuffer);

              typename BufferInfoMap::iterator bufinItr;
              if ((bufinItr = bufferInputs.find(input.attrName)) == bufferInputs.end()) {
                auto insert = bufferInputs.emplace(input.attrName, input.dataLayout);
                CHECK(insert.second);
                bufinItr = insert.first;
              }

              bufferInputs.modify(bufinItr,
                                  BufferInfo::AddNewBufferData(
                                      gpuIdx, thrustDataPtr, bitr->second.numBytes, gllayoutbuffer, invalidKey));
            }
#else
          CHECK(false) << "Vega operator buffer evaluation requires CUDA";
#endif  // HAVE_CUDA
          }
        });

    _cachedResult = _evaluate(bufferInputs, dependentVals);
    _dirty = false;
  }
  return _cachedResult;
}

bool XformOp::isDirty() const {
  if (!_dirty) {
    auto depInfoPtr = _getDependencyOps();
    if (depInfoPtr) {
      for (const auto& item : *depInfoPtr) {
        if (item.second->isDirty()) {
          return true;
        }
      }
    }
  }
  return _dirty;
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

}  // namespace QueryRenderer
