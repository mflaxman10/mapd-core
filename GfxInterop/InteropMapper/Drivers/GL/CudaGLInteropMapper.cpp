#ifdef HAVE_CUDA
#ifdef OMNISCI_GL
#include "GfxInterop/InteropMapper/Drivers/GL/CudaGLInteropMapper.h"

// don't reorder
#if CUDA_VERSION < 10010
using namespace gl;  // note, we need to do this before importing from cudaGL.h
#endif               // CUDA_VERSION < 10010
#include <cudaGL.h>

#include "GfxInterop/Utils/CudaErrorCheck.h"
#include "Shared/scope.h"

namespace gfx {

namespace {
constexpr uint64_t max_buffer_size() {
  return 0x1660000000;  // max buf size of 96GB (max gpu mem using NVLink with a )
}

constexpr uint64_t max_4byte_int() {
  return 0xFFFFFFFF;
}

//
// validates that the currently active cuda context matches a device id.
// returns current active context
//
CUcontext validate_active_cuda_context(DeviceId device_id) {
  CUcontext cuda_context;
  CUdevice cuda_context_device;

  CHECK_RENDER_CUDA_ERRORS(cuCtxGetCurrent(&cuda_context), device_id);
  CHECK(cuda_context);

  CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&cuda_context_device), device_id);
  CHECK_EQ(cuda_context_device, static_cast<int>(device_id));

  return cuda_context;
}

//
// validates that the currently active cuda context matches a device id/cuda_context.
//
void validate_active_cuda_context(DeviceId device_id, CUcontext in_cuda_context) {
  auto current_cuda_context = validate_active_cuda_context(device_id);
  CHECK_EQ(current_cuda_context, in_cuda_context);
}

}  // namespace

CudaGLInteropMapper::CudaGLInteropMapper(BufferWrapper& source_buffer)
    : InteropMapper{source_buffer}
    , cuda_resource_ctx_{nullptr}
    , cuda_gfx_resource_{nullptr} {}

CudaGLInteropMapper::~CudaGLInteropMapper() {
  if (cuda_gfx_resource_) {
    auto device_id = getDeviceId();
    CUcontext current_cuda_context;
    CUresult result = cuCtxGetCurrent(&current_cuda_context);

    if (result != CUDA_ERROR_DEINITIALIZED && result != CUDA_ERROR_NOT_INITIALIZED) {
      // verify that cuda's not being shut down.
      // This destructor may have been triggered
      // by a program exit, therefore cuda could
      // be in shutdown mode before we get here.

      CHECK_RENDER_CUDA_ERRORS(result, device_id);
      CHECK(cuda_resource_ctx_);
      CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(cuda_resource_ctx_), device_id);
      ScopeGuard reset_cuda_context = [&current_cuda_context, device_id] {
        CHECK_RENDER_CUDA_ERRORS(cuCtxSetCurrent(current_cuda_context), device_id);
      };

      // make sure the resource is unmapped and unregistered
      if (isMapped()) {
        unmapImpl();
      }
    }
  }
}

void CudaGLInteropMapper::initCudaGraphicsResource() {
  if (!cuda_gfx_resource_) {
    CHECK(cuda_resource_ctx_ == nullptr);

    auto device_id = getDeviceId();
    auto active_cuda_context = validate_active_cuda_context(device_id);
    CHECK(active_cuda_context != nullptr);
    auto resource_handle = static_cast<GLuint>(source_buffer_.getResourceHandle());
    CHECK_NE(resource_handle, GLuint(0));

    CUgraphicsResource internal_cuda_gfx_resource;
    CUresult result = cuGraphicsGLRegisterBuffer(
        &internal_cuda_gfx_resource, resource_handle, CU_GRAPHICS_REGISTER_FLAGS_NONE);

    if (result == CUDA_ERROR_UNKNOWN || result == CUDA_ERROR_NOT_SUPPORTED) {
      throw OutOfGpuMemoryError(
          "Cuda error code=" + std::to_string(result) +
          ", CUDA_ERROR_UNKNOWN/CUDA_ERROR_NOT_SUPPORTED, possibly not enough gpu "
          "memory available for the requested buffer size of " +
          std::to_string(source_buffer_.getNumBytes()) + " bytes on gpu " +
          std::to_string(device_id) + ".");
    }

    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(result,
                                      device_id,
                                      "registering cuda/gl interop buffer of type " +
                                          to_string(source_buffer_.getType()));

    cuda_gfx_resource_ = internal_cuda_gfx_resource;
    cuda_resource_ctx_ = active_cuda_context;
  }
}

InteropMappedBufferDescriptor CudaGLInteropMapper::mapImpl() {
  const auto device_id = getDeviceId();

  CUdeviceptr device_ptr;
  uint64_t mapped_byte_size{0};
  auto num_buffer_bytes = source_buffer_.getNumBytes();

  // now map the buffer for cuda
  initCudaGraphicsResource();
  CHECK(cuda_gfx_resource_);

  CUresult result = cuGraphicsMapResources(1, &cuda_gfx_resource_, 0);
  if (result == CUDA_ERROR_UNKNOWN || result == CUDA_ERROR_NOT_SUPPORTED) {
    throw OutOfGpuMemoryError(
        "Cuda error code=" + std::to_string(result) +
        ", CUDA_ERROR_UNKNOWN/CUDA_ERROR_NOT_SUPPORTED mapping buffer to cuda, "
        "possibly not enough gpu memory available for the requested buffer size of " +
        std::to_string(source_buffer_.getNumBytes()) + " bytes.");
  }
  CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
      result,
      device_id,
      "mapping gl buffer for cuda " + to_string(source_buffer_.getResourceType()));

  try {
    // NOTE: so it seems that although the second argument to
    // cuGraphicsResourceGetMappedPointer() is a size_t*, from experimentation its seems
    // the nvidia driver only works on a 32-bit unsigned value. What's also odd, from
    // experimentation, that if you map a buffer with a size > uint32_t limit (i.e.
    // 4294967296), the returned value of the size_t* argument is the difference between
    // max(uint32_t) and value. So there is odd logic below in an attempt to get the
    // appopriate mapped byte size into a 64-bit value. This was observed with empirical
    // evidence on 410.66 drivers on ubuntu 18.04 (10/18/2018). The logic below is an
    // attempt to be safe in case the driver were to change in the future and work
    // appropriately on 64-bit size_t
    RUNTIME_EX_ASSERT(num_buffer_bytes <= max_buffer_size(),
                      "Only buffers less than size " + std::to_string(max_buffer_size()) +
                          " are supported.");

    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsResourceGetMappedPointer(&device_ptr,
                                           reinterpret_cast<size_t*>(&mapped_byte_size),
                                           cuda_gfx_resource_),
        device_id,
        "getting cuda-mapped pointer for gl buffer " +
            to_string(source_buffer_.getResourceType()));

    if (num_buffer_bytes == (mapped_byte_size & max_4byte_int())) {
      mapped_byte_size = num_buffer_bytes;
    } else if (num_buffer_bytes > max_4byte_int()) {
      for (uint64_t i = 1; i <= (max_buffer_size() >> 32); ++i) {
        // going bit-by-bit to capture the real mapped buffer size due to the NOTE above.
        // With a 96GB max buffer size, this loop will iterate a max 22 times
        // (0x166FFFFFFF >> 32)
        if (num_buffer_bytes == (i << 32) + (mapped_byte_size & max_4byte_int())) {
          mapped_byte_size = num_buffer_bytes;
          break;
        }
      }
    }
  } catch (...) {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsUnmapResources(1, (CUgraphicsResource*)&cuda_gfx_resource_, 0),
        device_id,
        "unmapping cuda/gl buffer of type " + to_string(source_buffer_.getType()) +
            " in error handler");
    std::rethrow_exception(std::current_exception());
  }

  LOG_IF(WARNING, mapped_byte_size != num_buffer_bytes)
      << "QueryBuffer " << device_id << ": couldn't successfully map all "
      << num_buffer_bytes << " bytes. Was only able to map " << mapped_byte_size
      << " bytes for cuda.";

  return {reinterpret_cast<decltype(InteropMappedBufferDescriptor::handle)>(device_ptr),
          mapped_byte_size};
}

void CudaGLInteropMapper::unmapImpl() noexcept {
  // unmap buffer object
  CHECK(isMapped());
  CHECK(cuda_gfx_resource_);
  auto device_id = getDeviceId();
  validate_active_cuda_context(device_id, cuda_resource_ctx_);

  CHECK_RENDER_CUDA_ERRORS(
      cuGraphicsUnmapResources(1, (CUgraphicsResource*)&cuda_gfx_resource_, 0),
      device_id);
  CHECK_RENDER_CUDA_ERRORS(cuGraphicsUnregisterResource(cuda_gfx_resource_), device_id);

  cuda_gfx_resource_ = nullptr;
  cuda_resource_ctx_ = nullptr;
}

}  // namespace gfx

#endif  // OMNISCI_GL
#endif  // HAVE_CUDA
