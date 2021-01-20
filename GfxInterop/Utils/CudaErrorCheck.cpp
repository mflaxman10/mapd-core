#include "GfxInterop/Utils/CudaErrorCheck.h"

#ifdef HAVE_CUDA

#include "GfxDriver/DeviceContext.h"

namespace gfx {

void checkRenderCudaErrors(const CUresult result,
                           const DeviceId device_id,
                           const char* file_name,
                           const int line_no) {
  if (result == CUDA_ERROR_INVALID_GRAPHICS_CONTEXT) {
    auto device_context = gfx::DeviceContext::getCurrentThreadDevice();
    if (!device_context) {
      LOG(FATAL) << "CUDA error code=" << result << ". No DeviceContext is set. "
                 << file_name << ":" << line_no;
    } else {
      LOG(FATAL) << "CUDA error code=" << result
                 << ". Current DeviceContext is on gpu: " << device_context->getGpuId()
                 << ", but expecting it to be on " << device_id << ". " << file_name
                 << ":" << line_no;
    }
  } else if (result == CUDA_ERROR_OUT_OF_MEMORY) {
    throw gfx::OutOfGpuMemoryError("Cuda out of memory error on gpu: " +
                                   std::to_string(device_id));
  } else {
    if (result != CUDA_SUCCESS) {
      const char* errorString{nullptr};
      cuGetErrorString(result, &errorString);
      LOG(FATAL) << "CUDA error code=" << result << " (" << errorString
                 << "): " << file_name << ":" << line_no;
    }
  }
}

}  // namespace gfx

#endif  // HAVE_CUDA
