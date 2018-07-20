#include "CudaUtils.h"

#include <CudaMgr/CudaMgr.h>
#include <Rendering/RenderError.h>
#include <Rendering/Renderer/GL/GLRenderer.h>
#include <Rendering/Renderer/GL/Resources/GLLayoutBuffer.h>

#include "../Data/BaseQueryDataTable.h"
#include "../RootCache.h"

#include <Shared/scope.h>

namespace QueryRenderer {

using ::Rendering::GL::Resources::GLLayoutManagerBuffer;

#ifdef HAVE_CUDA

void checkRenderCudaErrors(const CUresult result,
                           const GpuId gpuId,
                           const char* filename,
                           const int lineno) {
  if (result == CUDA_ERROR_INVALID_GRAPHICS_CONTEXT) {
    auto renderer = ::Rendering::GL::GLRenderer::getCurrentThreadRenderer();
    if (!renderer) {
      CHECK(false) << "CUDA error code=" << result
                   << ". No gl context is set as current. " << filename << ":" << lineno;
    } else {
      CHECK(false) << "CUDA error code=" << result
                   << ". Current context is on gpu: " << renderer->getGpuId()
                   << ", but expecting it to be on " << gpuId << ". " << filename << ":"
                   << lineno;
    }
  } else if (result == CUDA_ERROR_OUT_OF_MEMORY) {
    throw Rendering::OutOfGpuMemoryError("Cuda out of memory error on gpu: " +
                                         std::to_string(gpuId));
  } else {
    CHECK(result == CUDA_SUCCESS)
        << "CUDA error code=" << result << ": " << filename << ":" << lineno;
  }
}

#endif  // HAVE_CUDA

CudaMappedBuffers::CudaMappedBuffers(const CudaMgr_Namespace::CudaMgr* cudaMgr,
                                     const RootCache* rootCache)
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

CudaMappedBuffers::~CudaMappedBuffers() {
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
            ::thrust::device_ptr<int8_t> thrustDataPtr =
                ::thrust::device_pointer_cast(devptr);
            auto glbuffer = bitr->first->getGLBufferPtr();
            CHECK(glbuffer);
            auto gllayoutbuffer = dynamic_cast<GLLayoutManagerBuffer*>(glbuffer.get());
            CHECK(gllayoutbuffer);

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
                                                             gllayoutbuffer,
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
