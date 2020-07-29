#include "QueryRenderer/Utils/CudaUtils.h"

#ifdef HAVE_CUDA

#include "GfxDriver/DeviceContext.h"

namespace QueryRenderer {

void checkRenderCudaErrors(const CUresult result,
                           const GpuId gpu_id,
                           const char* filename,
                           const int lineno) {
  if (result == CUDA_ERROR_INVALID_GRAPHICS_CONTEXT) {
    auto device_context = gfx::DeviceContext::getCurrentThreadDevice();
    if (!device_context) {
      CHECK(false) << "CUDA error code=" << result
                   << ". No gl context is set as current. " << filename << ":" << lineno;
    } else {
      CHECK(false) << "CUDA error code=" << result
                   << ". Current context is on gpu: " << device_context->getGpuId()
                   << ", but expecting it to be on " << gpu_id << ". " << filename << ":"
                   << lineno;
    }
  } else if (result == CUDA_ERROR_OUT_OF_MEMORY) {
    throw gfx::OutOfGpuMemoryError("Cuda out of memory error on gpu: " +
                                   std::to_string(gpu_id));
  } else {
    CHECK(result == CUDA_SUCCESS)
        << "CUDA error code=" << result << ": " << filename << ":" << lineno;
  }
}

}  // namespace QueryRenderer

#endif  // HAVE_CUDA
