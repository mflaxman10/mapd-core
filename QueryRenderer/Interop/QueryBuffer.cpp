#include "QueryBuffer.h"
#include <Rendering/Renderer/GL/GLRenderer.h>
#include <Rendering/Renderer/GL/Resources/GLBaseBuffer.h>
#include <Rendering/Renderer/GL/GLResourceManager.h>

using namespace gl;  // note, we need to do this before importing from cudaGL.h

#ifdef HAVE_CUDA
#include "../Utils/CudaUtils.h"
#include <cudaGL.h>
#endif  // HAVE_CUDA

namespace QueryRenderer {

QueryBuffer::QueryBuffer(BufType type)
    : _type(type),
      _isActive(false),
#ifdef HAVE_CUDA
      _usedBytes(0),
      _activeDevPtr(0),
      _activeUsedBytes(0),
      _cudaResourceMap() {
#else
      _usedBytes(0){
#endif  // HAVE_CUDA
}

QueryBuffer::~QueryBuffer() {
#ifdef HAVE_CUDA
  // NOTE:   there can only be one registered graphics resource per context
  // see: https://docs.nvidia.com/cuda/cuda-c-programming-guide/#graphics-interoperability
  // as it states in that document:
  // "Each CUDA context which intends to use the resource is required to register it separately."
  // So, we are maintaining registered resources via an unordered_map by context.
  // TODO(croot): should we let the caller be responsible for registering the resource
  // instead and pass it as an argument?

  // return to the previous cuda context after
  // unregistering all remaining resources
  // for each context
  if (_cudaResourceMap.size()) {
    auto gpuId = _getGpuId();
    if (_bufRsrc) {
      if (_bufRsrc->isUsable()) {
        CUcontext currCudaCtx;
        CUresult result = cuCtxGetCurrent(&currCudaCtx);

        // NOTE: We're not checking for CUDA_ERROR_NOT_INITIALIZED
        // since CUDA should have been initialized if there's something in
        // _cudaResourceMap.
        if (result != CUDA_ERROR_DEINITIALIZED) {
          // verify that cuda's not being shut down.
          // This destructor may have been triggered
          // by a program exit, therefore cuda could
          // be in shutdown mode before we get here.

          CHECK_RENDER_CUDA_ERRORS(result, gpuId);
          for (const auto& item : _cudaResourceMap) {
            CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(item.first), gpuId);
            CHECK_RENDER_CUDA_ERRORS(cuGraphicsUnregisterResource(item.second), gpuId);
          }
          CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(currCudaCtx), gpuId);
        }
      } else {
        LOG(WARNING) << "QueryBuffer of type: " << _type
                     << " has a gl resource of type: " << _bufRsrc->getResourceType()
                     << " that is partially destroyed (unusable). There are " << _cudaResourceMap.size()
                     << " cuda resources possibly left dangling on gpu " << gpuId << ".";
      }
    }
  }
#endif  // HAVE_CUDA
}

size_t QueryBuffer::_getGpuId() const {
  CHECK(_bufRsrc != nullptr);
  ::Rendering::GL::GLRenderer* renderer = _bufRsrc->getGLRenderer();
  CHECK(renderer);
  return renderer->getGpuId();
}

std::string QueryBuffer::_printInfo() const {
  return "num bytes: " + std::to_string(getNumBytes()) + ", num used bytes: " + std::to_string(getNumUsedBytes()) +
         ", resource id: " + (_bufRsrc ? std::to_string(_bufRsrc->getId()) : "undefined");
}

#ifdef HAVE_CUDA
CudaHandle QueryBuffer::getCudaHandleForCudaUse(const bool useAllAllocatedBytes) {
  const auto gpuId = _getGpuId();

  // TODO(croot): what if the buffer is already being used in some operation.
  // We may want to look into some kind of command queue on the buffers,
  // using some kind of sync object or the like
  bool mapped = false;
  if (!_isActive) {
    // now map the buffer for cuda
    CUgraphicsResource cudaRsrc = _getCudaGraphicsResource();
    _mapCudaGraphicsResource(cudaRsrc);

    CHECK(_bufRsrc);
    size_t numBufBytes = _bufRsrc->getNumBytes();

    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(cuGraphicsResourceGetMappedPointer(&_activeDevPtr, &_activeUsedBytes, cudaRsrc),
                                      gpuId,
                                      "mapping cuda buffer " + std::string(*this));

    if (useAllAllocatedBytes) {
      LOG_IF(ERROR, _activeUsedBytes != numBufBytes)
          << "QueryBuffer " << gpuId << ": couldn't successfully map all " << numBufBytes
          << " bytes. Was only able to map " << _activeUsedBytes << " bytes for cuda.";

    } else {
      LOG_IF(WARNING, _activeUsedBytes != numBufBytes)
          << "QueryBuffer " << gpuId << ": couldn't successfully map all " << numBufBytes
          << " bytes. Was only able to map " << _activeUsedBytes << " bytes for cuda.";
    }

    _isActive = true;
    mapped = true;
  }

  return CudaHandle(reinterpret_cast<void*>(_activeDevPtr), _activeUsedBytes, mapped);
}

void QueryBuffer::unsetCudaHandleForRenderUse() {
  if (!_isActive) {
    return;
  }

  // unmap buffer object
  CUgraphicsResource cudaRsrc = _getCudaGraphicsResource();
  _unmapCudaGraphicsResource(cudaRsrc);

  _isActive = false;
  _activeDevPtr = 0;
  _activeUsedBytes = 0;
}

CudaHandle QueryBuffer::getCudaHandlePreQuery(const bool useAllAllocatedBytes) {
  // Handling the state of the buffer since the GL VBO needs to be mapped/unmapped to/from a CUDA buffer.
  // Managing the state ensures that the mapping/unmapping is done in the appropriate order.

  // TODO(croot): make thread safe? There is already a mutex in the QueryRenderManager class
  // so it is essentially thread safe now, but perhaps that mutex should be
  // here, or an additional one here. Might improve thread performance.
  CHECK(_type == BufType::QUERY_RESULT_BUFFER);
  return getCudaHandleForCudaUse(useAllAllocatedBytes);
}
#endif  // HAVE_CUDA

void QueryBuffer::updatePostQuery(size_t numUsedBytes) {
  CHECK(_type == BufType::QUERY_RESULT_BUFFER);

  _usedBytes = numUsedBytes;

#ifdef HAVE_CUDA
  unsetCudaHandleForRenderUse();
#endif
}

void QueryBuffer::resize(size_t numBytes) {
  // NOTE: it is not suggested to use this method frequently.
  // It seems there is a mismanagement of the memory on
  // the device side if a handful of buffers are resizing
  // frequently at around the same time -- I (croot) have run into
  // eventual Xid memory errors doing this. Rebuild is the
  // perferred method in such a case.
  RUNTIME_EX_ASSERT(!_isActive, "Cannot resize a buffer while it is currently mapped for cuda.");

  if (_bufRsrc) {
    if (numBytes != _bufRsrc->getNumBytes()) {
#ifdef HAVE_CUDA
      if (_type == BufType::QUERY_RESULT_BUFFER) {
        _removeCudaGraphicsResource();
      }
#endif  // HAVE_CUDA

      _bufRsrc->bufferData(nullptr, numBytes);

#ifdef HAVE_CUDA
      if (_type == BufType::QUERY_RESULT_BUFFER) {
        _initCudaGraphicsResource();
      }
#endif  // HAVE_CUDA
    }

    reset();
  }
}

void QueryBuffer::rebuild(size_t numBytes) {
  RUNTIME_EX_ASSERT(!_isActive, "Cannot rebuild a buffer while it is currently mapped for cuda.");

  if (_bufRsrc) {
    if (numBytes != _bufRsrc->getNumBytes()) {
#ifdef HAVE_CUDA
      if (_type == BufType::QUERY_RESULT_BUFFER) {
        _removeCudaGraphicsResource();
      }
#endif  // HAVE_CUDA

      _bufRsrc->rebuild(nullptr, numBytes);

#ifdef HAVE_CUDA
      if (_type == BufType::QUERY_RESULT_BUFFER) {
        _initCudaGraphicsResource();
      }
#endif  // HAVE_CUDA
    }

    reset();
  }
}

QueryBuffer::operator std::string() const {
  return "QueryBuffer(" + _printInfo() + ")";
}

#ifdef HAVE_CUDA
void QueryBuffer::_initCudaGraphicsResource() {
  CUcontext currCudaCtx;
  CUdevice ctxDevice;

  CHECK(!_isActive);

  auto gpuId = _getGpuId();
  CHECK_RENDER_CUDA_ERRORS(cuCtxGetCurrent(&currCudaCtx), gpuId);
  CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&ctxDevice), gpuId);

  RUNTIME_EX_ASSERT(ctxDevice == static_cast<int>(gpuId),
                    "QueryBuffer " + std::to_string(gpuId) + ": Invalid cuda context for QueryBuffer. Device " +
                        std::to_string(ctxDevice) + " for cuda context does not match the QueryBuffer device " +
                        std::to_string(gpuId));

  CHECK(currCudaCtx != nullptr);
  CHECK(_bufRsrc);
  GLuint rsrcId = _bufRsrc->getId();
  CHECK(rsrcId);

  const auto itr = _cudaResourceMap.find(currCudaCtx);
  if (itr == _cudaResourceMap.end()) {
    CUgraphicsResource rsrc;
    CUresult result = cuGraphicsGLRegisterBuffer(&rsrc, rsrcId, CU_GRAPHICS_REGISTER_FLAGS_NONE);

    if (result == CUDA_ERROR_UNKNOWN || result == CUDA_ERROR_NOT_SUPPORTED) {
      throw ::Rendering::OutOfGpuMemoryError("Cuda error code=" + std::to_string(result) +
                                             ", CUDA_ERROR_UNKNOWN/CUDA_ERROR_NOT_SUPPORTED, possibly not enough gpu "
                                             "memory available for the requested buffer size of " +
                                             std::to_string(_bufRsrc->getNumBytes()) + " bytes.");
    }

    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(result, gpuId, "registering query buffer " + std::string(*this));
    _cudaResourceMap.insert(std::make_pair(currCudaCtx, rsrc));
  }
}

void QueryBuffer::_removeCudaGraphicsResource() {
  CUcontext currCudaCtx;
  CUdevice ctxDevice;

  CHECK(_type == BufType::QUERY_RESULT_BUFFER && !_isActive);

  auto gpuId = _getGpuId();
  CHECK_RENDER_CUDA_ERRORS(cuCtxGetCurrent(&currCudaCtx), gpuId);
  CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&ctxDevice), gpuId);

  RUNTIME_EX_ASSERT(ctxDevice == static_cast<int>(gpuId),
                    "QueryBuffer " + std::to_string(gpuId) + ": Invalid cuda context for QueryBuffer. Device " +
                        std::to_string(ctxDevice) + " for cuda context does not match the QueryBuffer device " +
                        std::to_string(gpuId));

  CHECK(currCudaCtx != nullptr);
  CHECK(_bufRsrc);
  GLuint rsrcId = _bufRsrc->getId();
  CHECK(rsrcId);

  const auto itr = _cudaResourceMap.find(currCudaCtx);
  if (itr != _cudaResourceMap.end()) {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsUnregisterResource(itr->second), gpuId, "unregistering query buffer " + std::string(*this));

    _cudaResourceMap.erase(itr);
  }
}

CUgraphicsResource QueryBuffer::_getCudaGraphicsResource() {
  CUcontext currCudaCtx;
  CUdevice ctxDevice;

  auto gpuId = _getGpuId();
  CHECK_RENDER_CUDA_ERRORS(cuCtxGetCurrent(&currCudaCtx), gpuId);
  CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&ctxDevice), gpuId);

  RUNTIME_EX_ASSERT(ctxDevice == static_cast<int>(gpuId),
                    "QueryBuffer " + std::to_string(gpuId) + ": Invalid cuda context for QueryBuffer. Device " +
                        std::to_string(ctxDevice) + " for cuda context does not match the QueryBuffer device " +
                        std::to_string(gpuId));

  CHECK(currCudaCtx != nullptr);
  CHECK(_bufRsrc);
  GLuint rsrcId = _bufRsrc->getId();
  CHECK(rsrcId);

  auto itr = _cudaResourceMap.find(currCudaCtx);
  if (itr == _cudaResourceMap.end()) {
    _initCudaGraphicsResource();
    itr = _cudaResourceMap.find(currCudaCtx);
    CHECK(itr != _cudaResourceMap.end());
  }
  return itr->second;
}

void QueryBuffer::_mapCudaGraphicsResource(CUgraphicsResource& rsrc) {
  if (_mappedCudaResources.find(rsrc) == _mappedCudaResources.end()) {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsMapResources(1, &rsrc, 0), _getGpuId(), "mapping query buffer " + std::string(*this));
    _mappedCudaResources.insert(rsrc);
  }  // already mapped otherwise
}

void QueryBuffer::_unmapCudaGraphicsResource(CUgraphicsResource& rsrc) {
  const auto itr = _mappedCudaResources.find(rsrc);
  if (itr != _mappedCudaResources.end()) {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsUnmapResources(1, &rsrc, 0), _getGpuId(), "unmapping query buffer " + std::string(*this));
    _mappedCudaResources.erase(itr);
  }
  // TODO(croot): throw an error if nothing to unmap?
}

#endif  // HAVE_CUDA

/**
 * QueryLayoutBuffer specialization for SSBOs
 */
template <>
void QueryLayoutBuffer<::Rendering::GL::Resources::GLShaderStorageBuffer,
                       ::Rendering::GL::Resources::GLShaderBlockLayout>::setQueryDataLayout(const std::set<std::string>&
                                                                                                supportedExtensions,
                                                                                            const QueryDataLayoutShPtr&
                                                                                                queryDataLayoutPtr,
                                                                                            size_t usedBytes,
                                                                                            size_t offsetBytes) {
  CHECK(queryDataLayoutPtr && getType() == QueryBuffer::BufType::QUERY_RESULT_BUFFER);
  BaseQueryLayoutBuffer::setQueryDataLayout(queryDataLayoutPtr);
  setBufferLayout(queryDataLayoutPtr->convertToSSBOLayout(supportedExtensions), usedBytes, offsetBytes);
}

QueryVertexBuffer::QueryVertexBuffer(QueryBuffer::BufType type)
    : QueryLayoutBuffer<::Rendering::GL::Resources::GLVertexBuffer>(type) {}

QueryVertexBuffer::QueryVertexBuffer(Rendering::GL::GLRenderer* renderer,
                                     Rendering::GL::Resources::BufferAccessType accessType,
                                     Rendering::GL::Resources::BufferAccessFreq accessFreq,
                                     QueryBuffer::BufType type)
    : QueryVertexBuffer(type) {
  _initBuffer(renderer, accessType, accessFreq);
}

QueryVertexBuffer::QueryVertexBuffer(Rendering::GL::GLRenderer* renderer,
                                     size_t numBytes,
                                     Rendering::GL::Resources::BufferAccessType accessType,
                                     Rendering::GL::Resources::BufferAccessFreq accessFreq,
                                     QueryBuffer::BufType type)
    : QueryLayoutBuffer<::Rendering::GL::Resources::GLVertexBuffer>(type) {
  _initBuffer(renderer, accessType, accessFreq, numBytes);
}

QueryVertexBuffer::~QueryVertexBuffer() {}

void QueryVertexBuffer::_initBuffer(Rendering::GL::GLRenderer* renderer,
                                    Rendering::GL::Resources::BufferAccessType accessType,
                                    Rendering::GL::Resources::BufferAccessFreq accessFreq,
                                    size_t numBytes) {
  if (!_bufRsrc) {
    Rendering::GL::GLResourceManagerShPtr rsrcMgr = renderer->getResourceManager();

    if (numBytes > 0) {
      _bufRsrc = rsrcMgr->createVertexBuffer(numBytes, accessType, accessFreq);
    } else {
      _bufRsrc = rsrcMgr->createVertexBuffer(accessType, accessFreq);
    }
  }
}

QueryResultVertexBuffer::QueryResultVertexBuffer(Rendering::GL::GLRenderer* renderer,
                                                 size_t numBytes,
                                                 Rendering::GL::Resources::BufferAccessType accessType,
                                                 Rendering::GL::Resources::BufferAccessFreq accessFreq)
    : QueryVertexBuffer(renderer, numBytes, accessType, accessFreq, QueryBuffer::BufType::QUERY_RESULT_BUFFER) {
#ifdef HAVE_CUDA
  _initCudaGraphicsResource();
#endif
}

QueryResultVertexBuffer::~QueryResultVertexBuffer() {}

QueryIndexBuffer::QueryIndexBuffer(QueryBuffer::BufType type) : QueryBuffer(type) {}

QueryIndexBuffer::QueryIndexBuffer(Rendering::GL::GLRenderer* renderer,
                                   size_t numBytes,
                                   ::Rendering::GL::Resources::GLIndexBuffer::IndexType indexType,
                                   ::Rendering::GL::Resources::BufferAccessType accessType,
                                   ::Rendering::GL::Resources::BufferAccessFreq accessFreq,
                                   QueryBuffer::BufType type)
    : QueryBuffer(type) {
  _initBuffer(renderer, indexType, accessType, accessFreq, numBytes);
}

QueryIndexBuffer::QueryIndexBuffer(::Rendering::GL::GLRenderer* renderer,
                                   const std::vector<unsigned char>& items,
                                   ::Rendering::GL::Resources::BufferAccessType accessType,
                                   ::Rendering::GL::Resources::BufferAccessFreq accessFreq,
                                   QueryBuffer::BufType type)
    : QueryBuffer(type) {
  ::Rendering::GL::GLResourceManagerShPtr rsrcMgr = renderer->getResourceManager();
  _bufRsrc = rsrcMgr->createIndexBuffer(items, accessType, accessFreq);
}

QueryIndexBuffer::QueryIndexBuffer(::Rendering::GL::GLRenderer* renderer,
                                   const std::vector<unsigned short>& items,
                                   ::Rendering::GL::Resources::BufferAccessType accessType,
                                   ::Rendering::GL::Resources::BufferAccessFreq accessFreq,
                                   QueryBuffer::BufType type)
    : QueryBuffer(type) {
  ::Rendering::GL::GLResourceManagerShPtr rsrcMgr = renderer->getResourceManager();
  _bufRsrc = rsrcMgr->createIndexBuffer(items, accessType, accessFreq);
}

QueryIndexBuffer::QueryIndexBuffer(::Rendering::GL::GLRenderer* renderer,
                                   const std::vector<unsigned int>& items,
                                   ::Rendering::GL::Resources::BufferAccessType accessType,
                                   ::Rendering::GL::Resources::BufferAccessFreq accessFreq,
                                   QueryBuffer::BufType type)
    : QueryBuffer(type) {
  ::Rendering::GL::GLResourceManagerShPtr rsrcMgr = renderer->getResourceManager();
  _bufRsrc = rsrcMgr->createIndexBuffer(items, accessType, accessFreq);
}

QueryIndexBuffer::~QueryIndexBuffer() {}

void QueryIndexBuffer::_initBuffer(::Rendering::GL::GLRenderer* renderer,
                                   ::Rendering::GL::Resources::GLIndexBuffer::IndexType indexType,
                                   ::Rendering::GL::Resources::BufferAccessType accessType,
                                   ::Rendering::GL::Resources::BufferAccessFreq accessFreq,
                                   size_t numBytes) {
  if (!_bufRsrc) {
    Rendering::GL::GLResourceManagerShPtr rsrcMgr = renderer->getResourceManager();

    if (numBytes > 0) {
      _bufRsrc = rsrcMgr->createIndexBuffer(numBytes, indexType, accessType, accessFreq);
    } else {
      _bufRsrc = rsrcMgr->createIndexBuffer(indexType, accessType, accessFreq);
    }
  }
}

QueryResultIndexBuffer::QueryResultIndexBuffer(Rendering::GL::GLRenderer* renderer,
                                               size_t numBytes,
                                               ::Rendering::GL::Resources::GLIndexBuffer::IndexType indexType,
                                               ::Rendering::GL::Resources::BufferAccessType accessType,
                                               ::Rendering::GL::Resources::BufferAccessFreq accessFreq)
    : QueryIndexBuffer(renderer,
                       numBytes,
                       indexType,
                       accessType,
                       accessFreq,
                       QueryBuffer::BufType::QUERY_RESULT_BUFFER) {
#ifdef HAVE_CUDA
  _initCudaGraphicsResource();
#endif
}

QueryResultIndexBuffer::~QueryResultIndexBuffer() {}

QueryShaderStorageBuffer::QueryShaderStorageBuffer(QueryBuffer::BufType type)
    : QueryLayoutBuffer<::Rendering::GL::Resources::GLShaderStorageBuffer,
                        ::Rendering::GL::Resources::GLShaderBlockLayout>(type) {}

QueryShaderStorageBuffer::QueryShaderStorageBuffer(Rendering::GL::GLRenderer* renderer,
                                                   Rendering::GL::Resources::BufferAccessType accessType,
                                                   Rendering::GL::Resources::BufferAccessFreq accessFreq,
                                                   QueryBuffer::BufType type)
    : QueryShaderStorageBuffer(type) {
  _initBuffer(renderer, accessType, accessFreq);
}

QueryShaderStorageBuffer::QueryShaderStorageBuffer(Rendering::GL::GLRenderer* renderer,
                                                   size_t numBytes,
                                                   ::Rendering::GL::Resources::BufferAccessType accessType,
                                                   ::Rendering::GL::Resources::BufferAccessFreq accessFreq,
                                                   QueryBuffer::BufType type)
    : QueryLayoutBuffer<::Rendering::GL::Resources::GLShaderStorageBuffer,
                        ::Rendering::GL::Resources::GLShaderBlockLayout>(type) {
  _initBuffer(renderer, accessType, accessFreq, numBytes);
}

QueryShaderStorageBuffer::~QueryShaderStorageBuffer() {}

void QueryShaderStorageBuffer::_initBuffer(::Rendering::GL::GLRenderer* renderer,
                                           ::Rendering::GL::Resources::BufferAccessType accessType,
                                           ::Rendering::GL::Resources::BufferAccessFreq accessFreq,
                                           size_t numBytes) {
  if (!_bufRsrc) {
    Rendering::GL::GLResourceManagerShPtr rsrcMgr = renderer->getResourceManager();

    if (numBytes > 0) {
      _bufRsrc = rsrcMgr->createShaderStorageBuffer(numBytes, accessType, accessFreq);
    } else {
      _bufRsrc = rsrcMgr->createShaderStorageBuffer(accessType, accessFreq);
    }
  }
}

QueryResultShaderStorageBuffer::QueryResultShaderStorageBuffer(Rendering::GL::GLRenderer* renderer,
                                                               size_t numBytes,
                                                               Rendering::GL::Resources::BufferAccessType accessType,
                                                               Rendering::GL::Resources::BufferAccessFreq accessFreq)
    : QueryShaderStorageBuffer(renderer, numBytes, accessType, accessFreq, QueryBuffer::BufType::QUERY_RESULT_BUFFER) {
#ifdef HAVE_CUDA
  _initCudaGraphicsResource();
#endif
}

QueryResultShaderStorageBuffer::~QueryResultShaderStorageBuffer() {}

QueryIndirectVbo::QueryIndirectVbo(QueryBuffer::BufType type) : QueryBuffer(type) {}

QueryIndirectVbo::QueryIndirectVbo(Rendering::GL::GLRenderer* renderer,
                                   size_t numBytes,
                                   ::Rendering::GL::Resources::BufferAccessType accessType,
                                   ::Rendering::GL::Resources::BufferAccessFreq accessFreq,
                                   QueryBuffer::BufType type)
    : QueryBuffer(type) {
  _initBuffer(renderer, accessType, accessFreq, numBytes);
}

QueryIndirectVbo::QueryIndirectVbo(::Rendering::GL::GLRenderer* renderer,
                                   const std::vector<::Rendering::GL::Resources::IndirectDrawVertexData>& items,
                                   ::Rendering::GL::Resources::BufferAccessType accessType,
                                   ::Rendering::GL::Resources::BufferAccessFreq accessFreq,
                                   QueryBuffer::BufType type)
    : QueryBuffer(type) {
  ::Rendering::GL::GLResourceManagerShPtr rsrcMgr = renderer->getResourceManager();
  _bufRsrc = rsrcMgr->createIndirectDrawVertexBuffer(items, accessType, accessFreq);
}

QueryIndirectVbo::~QueryIndirectVbo() {}

void QueryIndirectVbo::_initBuffer(::Rendering::GL::GLRenderer* renderer,
                                   ::Rendering::GL::Resources::BufferAccessType accessType,
                                   ::Rendering::GL::Resources::BufferAccessFreq accessFreq,
                                   size_t numBytes) {
  if (!_bufRsrc) {
    Rendering::GL::GLResourceManagerShPtr rsrcMgr = renderer->getResourceManager();

    if (numBytes > 0) {
      _bufRsrc = rsrcMgr->createIndirectDrawVertexBuffer(numBytes, accessType, accessFreq);
    } else {
      _bufRsrc = rsrcMgr->createIndirectDrawVertexBuffer(accessType, accessFreq);
    }
  }
}

QueryResultIndirectVbo::QueryResultIndirectVbo(Rendering::GL::GLRenderer* renderer,
                                               size_t numBytes,
                                               ::Rendering::GL::Resources::BufferAccessType accessType,
                                               ::Rendering::GL::Resources::BufferAccessFreq accessFreq)
    : QueryIndirectVbo(renderer, numBytes, accessType, accessFreq, QueryBuffer::BufType::QUERY_RESULT_BUFFER) {
#ifdef HAVE_CUDA
  _initCudaGraphicsResource();
#endif
}

QueryResultIndirectVbo::~QueryResultIndirectVbo() {}

QueryIndirectIbo::QueryIndirectIbo(QueryBuffer::BufType type) : QueryBuffer(type) {}

QueryIndirectIbo::QueryIndirectIbo(Rendering::GL::GLRenderer* renderer,
                                   size_t numBytes,
                                   ::Rendering::GL::Resources::BufferAccessType accessType,
                                   ::Rendering::GL::Resources::BufferAccessFreq accessFreq,
                                   QueryBuffer::BufType type)
    : QueryBuffer(type) {
  _initBuffer(renderer, accessType, accessFreq, numBytes);
}

QueryIndirectIbo::QueryIndirectIbo(::Rendering::GL::GLRenderer* renderer,
                                   const std::vector<::Rendering::GL::Resources::IndirectDrawIndexData>& items,
                                   ::Rendering::GL::Resources::BufferAccessType accessType,
                                   ::Rendering::GL::Resources::BufferAccessFreq accessFreq,
                                   QueryBuffer::BufType type)
    : QueryBuffer(type) {
  ::Rendering::GL::GLResourceManagerShPtr rsrcMgr = renderer->getResourceManager();
  _bufRsrc = rsrcMgr->createIndirectDrawIndexBuffer(items, accessType, accessFreq);
}

QueryIndirectIbo::~QueryIndirectIbo() {}

void QueryIndirectIbo::_initBuffer(::Rendering::GL::GLRenderer* renderer,
                                   ::Rendering::GL::Resources::BufferAccessType accessType,
                                   ::Rendering::GL::Resources::BufferAccessFreq accessFreq,
                                   size_t numBytes) {
  if (!_bufRsrc) {
    Rendering::GL::GLResourceManagerShPtr rsrcMgr = renderer->getResourceManager();

    if (numBytes > 0) {
      _bufRsrc = rsrcMgr->createIndirectDrawIndexBuffer(numBytes, accessType, accessFreq);
    } else {
      _bufRsrc = rsrcMgr->createIndirectDrawIndexBuffer(accessType, accessFreq);
    }
  }
}

QueryResultIndirectIbo::QueryResultIndirectIbo(Rendering::GL::GLRenderer* renderer,
                                               size_t numBytes,
                                               ::Rendering::GL::Resources::BufferAccessType accessType,
                                               ::Rendering::GL::Resources::BufferAccessFreq accessFreq)
    : QueryIndirectIbo(renderer, numBytes, accessType, accessFreq, QueryBuffer::BufType::QUERY_RESULT_BUFFER) {
#ifdef HAVE_CUDA
  _initCudaGraphicsResource();
#endif
}

QueryResultIndirectIbo::~QueryResultIndirectIbo() {}

std::string to_string(const QueryBuffer::BufType value) {
  switch (value) {
    case QueryBuffer::BufType::QUERY_BUFFER:
      return "QUERY_BUFFER";
    case QueryBuffer::BufType::QUERY_RESULT_BUFFER:
      return "QUERY_RESULT_BUFFER";
  }
  return "";
}

}  // namespace QueryRenderer

std::ostream& operator<<(std::ostream& os, const QueryRenderer::QueryBuffer::BufType value) {
  os << ::QueryRenderer::to_string(value);
  return os;
}
