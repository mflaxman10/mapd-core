#include "QueryBuffer.h"
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/Drivers/GL/Resources/GLBaseBuffer.h>
#include <GfxDriver/Resources/ResourceManager.h>

#ifdef HAVE_CUDA
#include "../Utils/CudaUtils.h"
// don't reorder
#include <cuda.h>
#if CUDA_VERSION < 10010
using namespace gl;  // note, we need to do this before importing from cudaGL.h
#endif               // CUDA_VERSION < 10010
#include <cudaGL.h>
#endif  // HAVE_CUDA

namespace QueryRenderer {

namespace {
namespace gfx = ::GfxDriver;
}

QueryBuffer::QueryBuffer(BufType type)
    : _bufRsrc(nullptr)
    , _type(type)
    , _isActive(false)
    ,
#ifdef HAVE_CUDA
    _usedBytes(0)
    , _activeDevPtr(0)
    , _activeUsedBytes(0)
    , _cudaResourceMap() {
#else
    _usedBytes(0){
#endif  // HAVE_CUDA
}

QueryBuffer::~QueryBuffer() {
#if HAVE_CUDA
  // all leaf classes should call _removeAllCudaResourceResources()
  // in their destructors prior to destroying the buffer resource
  CHECK(_cudaResourceMap.size() == 0);
  CHECK(_bufRsrc == nullptr);
#endif
}

int32_t QueryBuffer::_getGpuId() const {
  CHECK(_bufRsrc != nullptr);
  return _bufRsrc->getDeviceContext().getGpuId();
}

std::string QueryBuffer::_printInfo() const {
  return "num bytes: " + std::to_string(getNumBytes()) +
         ", num used bytes: " + std::to_string(getNumUsedBytes()) + ", resource id: " +
         (_bufRsrc ? std::to_string(_bufRsrc->getResourceHandle()) : "undefined");
}

#ifdef HAVE_CUDA
namespace {
constexpr uint64_t maxBufSize() {
  return 0x1660000000;  // max buf size of 96GB (max gpu mem using NVLink)
}

constexpr uint64_t max4ByteInt() {
  return 0xFFFFFFFF;
}
}  // namespace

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
    auto numBufBytes = _bufRsrc->getNumBytes();

    // NOTE: so it seems that although the second argument to
    // cuGraphicsResourceGetMappedPointer() is a size_t*, from experimentation its seems
    // the nvidia driver only works on a 32-bit unsigned value. What's also odd, from
    // experimentation, that if you map a buffer with a size > uint32_t limit (i.e.
    // 4294967296), the returned value of the size_t* argument is the difference between
    // max(uint32_t) and value. So there is odd logic below in an attempt to get the
    // appopriate mapped byte size into a 64-bit value. This was observed with empirical
    // evidence on 410.66 drivers on ubuntu 18.04 (10/18/2018).
    // The logic below is an attempt to be safe in case the driver were to change in the
    // future and work appropriately on 64-bit size_t
    RUNTIME_EX_ASSERT(numBufBytes <= maxBufSize(),
                      "Only buffers less than size " + std::to_string(maxBufSize()) +
                          " are supported.");
    uint64_t mappedBytes = 0;
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsResourceGetMappedPointer(
            &_activeDevPtr, reinterpret_cast<size_t*>(&mappedBytes), cudaRsrc),
        gpuId,
        "mapping cuda buffer " + std::string(*this));

    _activeUsedBytes = mappedBytes;
    if (numBufBytes == mappedBytes || numBufBytes == (mappedBytes & max4ByteInt())) {
      _activeUsedBytes = numBufBytes;
    } else if (numBufBytes > max4ByteInt()) {
      for (uint64_t i = 1; i <= (maxBufSize() >> 32); ++i) {
        // only going 0x8FFFFFFFF deep here, so max of 38.5GB buffer
        // TODO(croot): should we go higher than this?
        if (numBufBytes == (i << 32) + (mappedBytes & max4ByteInt())) {
          _activeUsedBytes = numBufBytes;
          break;
        }
      }
    }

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
  // Handling the state of the buffer since the GL VBO needs to be mapped/unmapped to/from
  // a CUDA buffer. Managing the state ensures that the mapping/unmapping is done in the
  // appropriate order.

  // TODO(croot): make thread safe? There is already a mutex in the QueryRenderManager
  // class so it is essentially thread safe now, but perhaps that mutex should be here, or
  // an additional one here. Might improve thread performance.
  CHECK(_type == BufType::QUERY_RESULT_BUFFER);
  return getCudaHandleForCudaUse(useAllAllocatedBytes);
}
#endif  // HAVE_CUDA

void QueryBuffer::updatePostQuery(uint64_t numUsedBytes) {
  CHECK(_type == BufType::QUERY_RESULT_BUFFER);

  _usedBytes = numUsedBytes;

#ifdef HAVE_CUDA
  unsetCudaHandleForRenderUse();
#endif
}

void QueryBuffer::rebuild(uint64_t numBytes) {
  RUNTIME_EX_ASSERT(!_isActive,
                    "Cannot rebuild a buffer while it is currently mapped for cuda.");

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
                    "QueryBuffer " + std::to_string(gpuId) +
                        ": Invalid cuda context for QueryBuffer. Device " +
                        std::to_string(ctxDevice) +
                        " for cuda context does not match the QueryBuffer device " +
                        std::to_string(gpuId));

  CHECK(currCudaCtx != nullptr);
  CHECK(_bufRsrc);
  GLuint rsrcHandle = _bufRsrc->getResourceHandle();
  CHECK(rsrcHandle);

  const auto itr = _cudaResourceMap.find(currCudaCtx);
  if (itr == _cudaResourceMap.end()) {
    CUgraphicsResource rsrc;
    CUresult result =
        cuGraphicsGLRegisterBuffer(&rsrc, rsrcHandle, CU_GRAPHICS_REGISTER_FLAGS_NONE);

    if (result == CUDA_ERROR_UNKNOWN || result == CUDA_ERROR_NOT_SUPPORTED) {
      throw gfx::OutOfGpuMemoryError(
          "Cuda error code=" + std::to_string(result) +
          ", CUDA_ERROR_UNKNOWN/CUDA_ERROR_NOT_SUPPORTED, possibly not enough gpu "
          "memory available for the requested buffer size of " +
          std::to_string(_bufRsrc->getNumBytes()) + " bytes.");
    }

    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        result, gpuId, "registering query buffer " + std::string(*this));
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
                    "QueryBuffer " + std::to_string(gpuId) +
                        ": Invalid cuda context for QueryBuffer. Device " +
                        std::to_string(ctxDevice) +
                        " for cuda context does not match the QueryBuffer device " +
                        std::to_string(gpuId));

  CHECK(currCudaCtx != nullptr);
  CHECK(_bufRsrc);
  GLuint rsrcHandle = _bufRsrc->getResourceHandle();
  CHECK(rsrcHandle);

  const auto itr = _cudaResourceMap.find(currCudaCtx);
  if (itr != _cudaResourceMap.end()) {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(cuGraphicsUnregisterResource(itr->second),
                                      gpuId,
                                      "unregistering query buffer " + std::string(*this));

    _cudaResourceMap.erase(itr);
  }
}

void QueryBuffer::_removeAllCudaGraphicsResources() {
  // NOTE:   there can only be one registered graphics resource per context
  // see: https://docs.nvidia.com/cuda/cuda-c-programming-guide/#graphics-interoperability
  // as it states in that document:
  // "Each CUDA context which intends to use the resource is required to register it
  // separately." So, we are maintaining registered resources via an unordered_map by
  // context.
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

        if (result != CUDA_ERROR_DEINITIALIZED && result != CUDA_ERROR_NOT_INITIALIZED) {
          // verify that cuda's not being shut down.
          // This destructor may have been triggered
          // by a program exit, therefore cuda could
          // be in shutdown mode before we get here.

          CHECK_RENDER_CUDA_ERRORS(result, gpuId);
          for (const auto& item : _cudaResourceMap) {
            CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(item.first), gpuId);

            // make sure the resource is unmapped before unregistering
            _unmapCudaGraphicsResource(item.second);

            CHECK_RENDER_CUDA_ERRORS(cuGraphicsUnregisterResource(item.second), gpuId);
          }
          CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(currCudaCtx), gpuId);
        }
      } else {
        LOG(WARNING) << "QueryBuffer of type: " << _type
                     << " has a gl resource of type: " << _bufRsrc->getResourceType()
                     << " that is partially destroyed (unusable). There are "
                     << _cudaResourceMap.size()
                     << " cuda resources possibly left dangling on gpu " << gpuId << ".";
      }
    }
  }
  _cudaResourceMap.clear();
}

CUgraphicsResource QueryBuffer::_getCudaGraphicsResource() {
  CUcontext currCudaCtx;
  CUdevice ctxDevice;

  auto gpuId = _getGpuId();
  CHECK_RENDER_CUDA_ERRORS(cuCtxGetCurrent(&currCudaCtx), gpuId);
  CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&ctxDevice), gpuId);

  RUNTIME_EX_ASSERT(ctxDevice == static_cast<int>(gpuId),
                    "QueryBuffer " + std::to_string(gpuId) +
                        ": Invalid cuda context for QueryBuffer. Device " +
                        std::to_string(ctxDevice) +
                        " for cuda context does not match the QueryBuffer device " +
                        std::to_string(gpuId));

  CHECK(currCudaCtx != nullptr);
  CHECK(_bufRsrc);
  GLuint rsrcHandle = _bufRsrc->getResourceHandle();
  CHECK(rsrcHandle);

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
    CUresult result = cuGraphicsMapResources(1, &rsrc, 0);

    if (result == CUDA_ERROR_UNKNOWN || result == CUDA_ERROR_NOT_SUPPORTED) {
      throw gfx::OutOfGpuMemoryError(
          "Cuda error code=" + std::to_string(result) +
          ", CUDA_ERROR_UNKNOWN/CUDA_ERROR_NOT_SUPPORTED mapping buffer to cuda, "
          "possibly not enough gpu "
          "memory available for the requested buffer size of " +
          std::to_string(_bufRsrc->getNumBytes()) + " bytes.");
    }

    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        result, _getGpuId(), "mapping query buffer " + std::string(*this));

    _mappedCudaResources.insert(rsrc);
  }  // already mapped otherwise
}

void QueryBuffer::_unmapCudaGraphicsResource(const CUgraphicsResource& rsrc) {
  const auto itr = _mappedCudaResources.find(rsrc);
  if (itr != _mappedCudaResources.end()) {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsUnmapResources(1, (CUgraphicsResource*)&rsrc, 0),
        _getGpuId(),
        "unmapping query buffer " + std::string(*this));
    _mappedCudaResources.erase(itr);
  }
  // TODO(croot): throw an error if nothing to unmap?
}

#endif  // HAVE_CUDA

/**
 * QueryLayoutBuffer specialization for SSBOs
 */
template <>
void QueryLayoutBuffer<gfx::ShaderStorageBuffer, gfx::ShaderBlockLayout>::
    setQueryDataLayout(const QueryDataLayoutShPtr& queryDataLayoutPtr,
                       uint64_t usedBytes,
                       uint64_t offsetBytes) {
  CHECK(queryDataLayoutPtr && getType() == QueryBuffer::BufType::QUERY_RESULT_BUFFER);
  BaseQueryLayoutBuffer::setQueryDataLayout(queryDataLayoutPtr);
  setBufferLayout(queryDataLayoutPtr->convertToSSBOLayout(), usedBytes, offsetBytes);
}

QueryVertexBuffer::QueryVertexBuffer(gfx::ResourceManager& rsrcMgr,
                                     gfx::BufferAccessType accessType,
                                     gfx::BufferAccessFreq accessFreq,
                                     QueryBuffer::BufType type)
    : QueryLayoutBuffer<gfx::VertexBuffer>(type), resource_mgr_(rsrcMgr) {
  _initBuffer(accessType, accessFreq);
}

QueryVertexBuffer::QueryVertexBuffer(gfx::ResourceManager& rsrcMgr,
                                     uint64_t numBytes,
                                     gfx::BufferAccessType accessType,
                                     gfx::BufferAccessFreq accessFreq,
                                     QueryBuffer::BufType type)
    : QueryLayoutBuffer<gfx::VertexBuffer>(type), resource_mgr_(rsrcMgr) {
  _initBuffer(accessType, accessFreq, numBytes);
}

QueryVertexBuffer::~QueryVertexBuffer() {
  _destroyBuffer();
}

void QueryVertexBuffer::_initBuffer(gfx::BufferAccessType accessType,
                                    gfx::BufferAccessFreq accessFreq,
                                    uint64_t numBytes) {
  if (!_bufRsrc) {
    if (numBytes > 0) {
      _bufRsrc = resource_mgr_.createBuffer(GfxDriver::BufferType::kVertexBuffer,
                                            "QueryVertexBuffer",
                                            numBytes,
                                            accessType,
                                            accessFreq);
    } else {
      _bufRsrc = resource_mgr_.createBuffer(GfxDriver::BufferType::kVertexBuffer,
                                            "QueryVertexBuffer",
                                            accessType,
                                            accessFreq);
    }
  }
}

void QueryVertexBuffer::_destroyBuffer() {
#ifdef HAVE_CUDA
  _removeAllCudaGraphicsResources();
#endif
  if (_bufRsrc) {
    resource_mgr_.destroyBuffer(_bufRsrc);
    _bufRsrc = nullptr;
  }
}

QueryResultVertexBuffer::QueryResultVertexBuffer(gfx::ResourceManager& rsrcMgr,
                                                 uint64_t numBytes,
                                                 gfx::BufferAccessType accessType,
                                                 gfx::BufferAccessFreq accessFreq)
    : QueryVertexBuffer(rsrcMgr,
                        numBytes,
                        accessType,
                        accessFreq,
                        QueryBuffer::BufType::QUERY_RESULT_BUFFER) {
#ifdef HAVE_CUDA
  _initCudaGraphicsResource();
#endif
}

QueryResultVertexBuffer::~QueryResultVertexBuffer() {}

QueryIndexBuffer::QueryIndexBuffer(gfx::ResourceManager& rsrcMgr,
                                   uint64_t numBytes,
                                   gfx::IndexBufferDataType data_type,
                                   gfx::BufferAccessType accessType,
                                   gfx::BufferAccessFreq accessFreq,
                                   QueryBuffer::BufType type)
    : QueryBuffer(type), resource_mgr_(rsrcMgr) {
  _initBuffer(data_type, accessType, accessFreq, numBytes);
}

QueryIndexBuffer::QueryIndexBuffer(gfx::ResourceManager& rsrcMgr,
                                   const std::vector<uint16_t>& items,
                                   gfx::BufferAccessType accessType,
                                   gfx::BufferAccessFreq accessFreq,
                                   QueryBuffer::BufType type)
    : QueryBuffer(type), resource_mgr_(rsrcMgr) {
  _bufRsrc = resource_mgr_.createIndexBuffer(
      "QueryIndexBuffer (uint16_t)", items, accessType, accessFreq);
}

QueryIndexBuffer::QueryIndexBuffer(gfx::ResourceManager& rsrcMgr,
                                   const std::vector<uint32_t>& items,
                                   gfx::BufferAccessType accessType,
                                   gfx::BufferAccessFreq accessFreq,
                                   QueryBuffer::BufType type)
    : QueryBuffer(type), resource_mgr_(rsrcMgr) {
  _bufRsrc = resource_mgr_.createIndexBuffer(
      "QueryIndexBuffer (uint32_t)", items, accessType, accessFreq);
}

QueryIndexBuffer::~QueryIndexBuffer() {
  _destroyBuffer();
}

void QueryIndexBuffer::_initBuffer(gfx::IndexBufferDataType data_type,
                                   gfx::BufferAccessType accessType,
                                   gfx::BufferAccessFreq accessFreq,
                                   uint64_t numBytes) {
  if (!_bufRsrc) {
    if (numBytes > 0) {
      _bufRsrc = resource_mgr_.createIndexBuffer(
          "QueryIndexBuffer (typed)", numBytes, data_type, accessType, accessFreq);
    } else {
      _bufRsrc = resource_mgr_.createIndexBuffer(
          "QueryIndexBuffer (typed)", data_type, accessType, accessFreq);
    }
  }
}

void QueryIndexBuffer::_destroyBuffer() {
#ifdef HAVE_CUDA
  _removeAllCudaGraphicsResources();
#endif
  if (_bufRsrc) {
    resource_mgr_.destroyBuffer(_bufRsrc);
    _bufRsrc = nullptr;
  }
}

QueryResultIndexBuffer::QueryResultIndexBuffer(gfx::ResourceManager& rsrcMgr,
                                               uint64_t numBytes,
                                               gfx::IndexBufferDataType data_type,
                                               gfx::BufferAccessType accessType,
                                               gfx::BufferAccessFreq accessFreq)
    : QueryIndexBuffer(rsrcMgr,
                       numBytes,
                       data_type,
                       accessType,
                       accessFreq,
                       QueryBuffer::BufType::QUERY_RESULT_BUFFER) {
#ifdef HAVE_CUDA
  _initCudaGraphicsResource();
#endif
}

QueryResultIndexBuffer::~QueryResultIndexBuffer() {}

QueryShaderStorageBuffer::QueryShaderStorageBuffer(gfx::ResourceManager& rsrcMgr,
                                                   gfx::BufferAccessType accessType,
                                                   gfx::BufferAccessFreq accessFreq,
                                                   QueryBuffer::BufType type)
    : QueryLayoutBuffer<gfx::ShaderStorageBuffer, gfx::ShaderBlockLayout>(type)
    , resource_mgr_(rsrcMgr) {
  _initBuffer(accessType, accessFreq);
}

QueryShaderStorageBuffer::QueryShaderStorageBuffer(gfx::ResourceManager& rsrcMgr,
                                                   uint64_t numBytes,
                                                   gfx::BufferAccessType accessType,
                                                   gfx::BufferAccessFreq accessFreq,
                                                   QueryBuffer::BufType type)
    : QueryLayoutBuffer<gfx::ShaderStorageBuffer, gfx::ShaderBlockLayout>(type)
    , resource_mgr_(rsrcMgr) {
  _initBuffer(accessType, accessFreq, numBytes);
}

QueryShaderStorageBuffer::~QueryShaderStorageBuffer() {
  _destroyBuffer();
}

void QueryShaderStorageBuffer::_initBuffer(gfx::BufferAccessType accessType,
                                           gfx::BufferAccessFreq accessFreq,
                                           uint64_t numBytes) {
  if (!_bufRsrc) {
    if (numBytes > 0) {
      _bufRsrc = resource_mgr_.createBuffer(GfxDriver::BufferType::kShaderStorageBuffer,
                                            "Query SSBO",
                                            numBytes,
                                            accessType,
                                            accessFreq);
    } else {
      _bufRsrc = resource_mgr_.createBuffer(GfxDriver::BufferType::kShaderStorageBuffer,
                                            "Query SSBO",
                                            accessType,
                                            accessFreq);
    }
  }
}

void QueryShaderStorageBuffer::_destroyBuffer() {
#ifdef HAVE_CUDA
  _removeAllCudaGraphicsResources();
#endif
  if (_bufRsrc) {
    resource_mgr_.destroyBuffer(_bufRsrc);
    _bufRsrc = nullptr;
  }
}

QueryResultShaderStorageBuffer::QueryResultShaderStorageBuffer(
    gfx::ResourceManager& rsrcMgr,
    uint64_t numBytes,
    gfx::BufferAccessType accessType,
    gfx::BufferAccessFreq accessFreq)
    : QueryShaderStorageBuffer(rsrcMgr,
                               numBytes,
                               accessType,
                               accessFreq,
                               QueryBuffer::BufType::QUERY_RESULT_BUFFER) {
#ifdef HAVE_CUDA
  _initCudaGraphicsResource();
#endif
}

QueryResultShaderStorageBuffer::~QueryResultShaderStorageBuffer() {}

QueryIndirectVbo::QueryIndirectVbo(gfx::ResourceManager& rsrcMgr,
                                   uint64_t numBytes,
                                   gfx::BufferAccessType accessType,
                                   gfx::BufferAccessFreq accessFreq,
                                   QueryBuffer::BufType type)
    : QueryBuffer(type), resource_mgr_(rsrcMgr) {
  _initBuffer(accessType, accessFreq, numBytes);
}

QueryIndirectVbo::QueryIndirectVbo(gfx::ResourceManager& rsrcMgr,
                                   const std::vector<gfx::IndirectDrawVertexData>& items,
                                   gfx::BufferAccessType accessType,
                                   gfx::BufferAccessFreq accessFreq,
                                   QueryBuffer::BufType type)
    : QueryBuffer(type), resource_mgr_(rsrcMgr) {
  _bufRsrc = resource_mgr_.createIndirectDrawVertexBuffer(
      "QueryIndirectVbo (items)", items, accessType, accessFreq);
}

QueryIndirectVbo::~QueryIndirectVbo() {
  _destroyBuffer();
}

void QueryIndirectVbo::_initBuffer(gfx::BufferAccessType accessType,
                                   gfx::BufferAccessFreq accessFreq,
                                   uint64_t numBytes) {
  if (!_bufRsrc) {
    if (numBytes > 0) {
      _bufRsrc =
          resource_mgr_.createBuffer(GfxDriver::BufferType::kIndirectDrawVertexBuffer,
                                     "QueryIndirectVbo",
                                     numBytes,
                                     accessType,
                                     accessFreq);
    } else {
      _bufRsrc =
          resource_mgr_.createBuffer(GfxDriver::BufferType::kIndirectDrawVertexBuffer,
                                     "QueryIndirectVbo",
                                     accessType,
                                     accessFreq);
    }
  }
}

void QueryIndirectVbo::_destroyBuffer() {
#ifdef HAVE_CUDA
  _removeAllCudaGraphicsResources();
#endif
  if (_bufRsrc) {
    resource_mgr_.destroyBuffer(_bufRsrc);
    _bufRsrc = nullptr;
  }
}

QueryResultIndirectVbo::QueryResultIndirectVbo(gfx::ResourceManager& rsrcMgr,
                                               uint64_t numBytes,
                                               gfx::BufferAccessType accessType,
                                               gfx::BufferAccessFreq accessFreq)
    : QueryIndirectVbo(rsrcMgr,
                       numBytes,
                       accessType,
                       accessFreq,
                       QueryBuffer::BufType::QUERY_RESULT_BUFFER) {
#ifdef HAVE_CUDA
  _initCudaGraphicsResource();
#endif
}

QueryResultIndirectVbo::~QueryResultIndirectVbo() {}

QueryIndirectIbo::QueryIndirectIbo(gfx::ResourceManager& rsrcMgr,
                                   uint64_t numBytes,
                                   gfx::BufferAccessType accessType,
                                   gfx::BufferAccessFreq accessFreq,
                                   QueryBuffer::BufType type)
    : QueryBuffer(type), resource_mgr_(rsrcMgr) {
  _initBuffer(accessType, accessFreq, numBytes);
}

QueryIndirectIbo::QueryIndirectIbo(gfx::ResourceManager& rsrcMgr,
                                   const std::vector<gfx::IndirectDrawIndexData>& items,
                                   gfx::BufferAccessType accessType,
                                   gfx::BufferAccessFreq accessFreq,
                                   QueryBuffer::BufType type)
    : QueryBuffer(type), resource_mgr_(rsrcMgr) {
  _bufRsrc = resource_mgr_.createIndirectDrawIndexBuffer(
      "QueryIndirectIbo (items)", items, accessType, accessFreq);
}

QueryIndirectIbo::~QueryIndirectIbo() {
  _destroyBuffer();
}

void QueryIndirectIbo::_initBuffer(gfx::BufferAccessType accessType,
                                   gfx::BufferAccessFreq accessFreq,
                                   uint64_t numBytes) {
  if (!_bufRsrc) {
    if (numBytes > 0) {
      _bufRsrc =
          resource_mgr_.createBuffer(GfxDriver::BufferType::kIndirectDrawIndexBuffer,
                                     "QueryIndirectIbo",
                                     numBytes,
                                     accessType,
                                     accessFreq);
    } else {
      _bufRsrc =
          resource_mgr_.createBuffer(GfxDriver::BufferType::kIndirectDrawIndexBuffer,
                                     "QueryIndirectIbo",
                                     accessType,
                                     accessFreq);
    }
  }
}

void QueryIndirectIbo::_destroyBuffer() {
#ifdef HAVE_CUDA
  _removeAllCudaGraphicsResources();
#endif
  if (_bufRsrc) {
    resource_mgr_.destroyBuffer(_bufRsrc);
    _bufRsrc = nullptr;
  }
}

QueryResultIndirectIbo::QueryResultIndirectIbo(gfx::ResourceManager& rsrcMgr,
                                               uint64_t numBytes,
                                               gfx::BufferAccessType accessType,
                                               gfx::BufferAccessFreq accessFreq)
    : QueryIndirectIbo(rsrcMgr,
                       numBytes,
                       accessType,
                       accessFreq,
                       QueryBuffer::BufType::QUERY_RESULT_BUFFER) {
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

std::ostream& operator<<(std::ostream& os, const QueryBuffer::BufType value) {
  os << to_string(value);
  return os;
}

}  // namespace QueryRenderer
