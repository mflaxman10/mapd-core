#include "QueryRenderer/Utils/CudaUtils.h"

#include "CudaMgr/CudaMgr.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/RenderError.h"
#include "GfxDriver/Resources/Buffer.h"
#include "GfxDriver/Resources/LayoutBuffer.h"
#include "QueryRenderer/Data/BaseQueryDataTable.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "Shared/scope.h"

namespace QueryRenderer {

QueryDataType CudaMappedBuffers::InputInfo::getTypeFromInputInfo(
    const CudaMappedBuffers::InputInfo& input) {
  CHECK(input.dataLayout);
  const auto& attrInfo = input.dataLayout->getAttributeInfo(input.attrName);
  return convertToQueryDataType(attrInfo.type);
}

#ifdef HAVE_CUDA

void checkRenderCudaErrors(const CUresult result,
                           const GpuId gpuId,
                           const char* filename,
                           const int lineno) {
  if (result == CUDA_ERROR_INVALID_GRAPHICS_CONTEXT) {
    auto deviceContext = ::GfxDriver::DeviceContext::getCurrentThreadDevice();
    if (!deviceContext) {
      CHECK(false) << "CUDA error code=" << result
                   << ". No gl context is set as current. " << filename << ":" << lineno;
    } else {
      CHECK(false) << "CUDA error code=" << result
                   << ". Current context is on gpu: " << deviceContext->getGpuId()
                   << ", but expecting it to be on " << gpuId << ". " << filename << ":"
                   << lineno;
    }
  } else if (result == CUDA_ERROR_OUT_OF_MEMORY) {
    throw GfxDriver::OutOfGpuMemoryError("Cuda out of memory error on gpu: " +
                                         std::to_string(gpuId));
  } else {
    CHECK(result == CUDA_SUCCESS)
        << "CUDA error code=" << result << ": " << filename << ":" << lineno;
  }
}

#endif  // HAVE_CUDA

CudaMappedBuffers::CudaMappedBuffers(const CudaMgr_Namespace::CudaMgr* cudaMgr,
                                     const GlobalRenderContext& globalContext)
    : _cudaMgr(cudaMgr), global_context_(globalContext) {
#ifndef HAVE_CUDA
  RUNTIME_EX_ASSERT(false, "Vega Transforms currently not supported without CUDA.");
#endif  // !HAVE_CUDA
  CHECK(cudaMgr);
#ifdef HAVE_CUDA
  CHECK_RENDER_CUDA_ERRORS(cuCtxGetCurrent(&_currCudaCtx), 0);
#endif  // HAVE_CUDA
}

CudaMappedBuffers::~CudaMappedBuffers() {
#ifdef HAVE_CUDA
  ScopeGuard atexit = [this] {
    CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(_currCudaCtx), 0);
  };
  ::GfxDriver::DeviceContext::ContextGuard ctx_guard(nullptr, true);

  auto& cudaCtxVector = _cudaMgr->getDeviceContexts();
  for (auto& item : mapped_buffers) {
    bool deviceactive = false;
    CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cudaCtxVector[item.first]), item.first);
    for (auto& bufitem : item.second) {
      if (bufitem.second.mapped) {
        if (!deviceactive) {
          auto buffer_wrapper = bufitem.first->getBufferWrapper();
          auto const& device_context = buffer_wrapper->getDeviceContext();
          ctx_guard.activate(&device_context);
          deviceactive = true;
        }
        bufitem.first->unsetCudaHandleForRenderUse();
      }
    }
  }
#endif  // HAVE_CUDA
}

CudaMappedBuffers::BufferInfoMap CudaMappedBuffers::getCudaBuffersForInputs(
    const QueryDataTableShPtr& inputDataPtr,
    const InputMap& inputs) {
  BufferInfoMap bufferInputs;
  std::for_each(
      inputs.begin(),
      inputs.end(),
      [this, &bufferInputs, &inputDataPtr](const auto& input) {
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
                invalidKey = std::make_shared<int64_t>(queryDataLayoutPtr->invalidKey);
              }
            }

#ifdef HAVE_CUDA
            auto gpuId = item.first;
            auto& cudaCtxVector = _cudaMgr->getDeviceContexts();
            const auto startGpuId = global_context_.getStartGpuId();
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
              auto& qrm_per_gpu_data = global_context_.getRootPerGpuData();
              auto perGpuItr = qrm_per_gpu_data.find(gpuId);
              CHECK(perGpuItr != qrm_per_gpu_data.end());
              // TODO(scb) pull this out and capture in the lambda instead?
              ::GfxDriver::DeviceContext::ContextGuard ctx_guard(
                  &(*perGpuItr)->getDeviceContext(), false);
              auto cudaHandle = buffer->getCudaHandleForCudaUse();
              auto insert = itr->second.insert({buffer, cudaHandle});
              CHECK(insert.second);
              bitr = insert.first;
            }

            auto devptr = reinterpret_cast<int8_t*>(bitr->second.handle);
            ::thrust::device_ptr<int8_t> thrustDataPtr =
                ::thrust::device_pointer_cast(devptr);
            auto buffer_wrapper = bitr->first->getBufferWrapper();
            auto layout_buffer =
                dynamic_cast<const GfxDriver::LayoutBuffer*>(buffer_wrapper);
            CHECK(layout_buffer);

            typename BufferInfoMap::iterator bufinItr;
            if ((bufinItr = bufferInputs.find(input.attrName)) == bufferInputs.end()) {
              auto insert =
                  bufferInputs.emplace(input.attrName, input.typeInfo, input.dataLayout);
              CHECK(insert.second);
              bufinItr = insert.first;
            }

            bufferInputs.modify(bufinItr,
                                BufferInfo::AddNewBufferData(gpuIdx,
                                                             thrustDataPtr,
                                                             bitr->second.numBytes,
                                                             layout_buffer,
                                                             invalidKey));
          }
#else
            CHECK(false) << "Vega operator buffer evaluation requires CUDA";
          }
#endif  // HAVE_CUDA
        }
      });
  return bufferInputs;
}

}  // namespace QueryRenderer
