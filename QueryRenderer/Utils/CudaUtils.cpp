#include "CudaUtils.h"

#ifdef HAVE_CUDA
#include <Rendering/RenderError.h>
#include <Rendering/Renderer/GL/GLRenderer.h>

namespace QueryRenderer {

void checkCudaErrors(CUresult result,
                     const char* filename,
                     int lineno,
                     const GpuId gpuId,
                     const std::string& outOfMemDuringStr) {
  if (result == CUDA_ERROR_INVALID_GRAPHICS_CONTEXT) {
    auto renderer = ::Rendering::GL::GLRenderer::getCurrentThreadRenderer();
    if (!renderer) {
      CHECK(false) << "CUDA error code=" << result << ". No gl context is set as current. " << filename << ":"
                   << lineno;
    } else {
      CHECK(false) << "CUDA error code=" << result << ". Current context is on gpu: " << renderer->getGpuId()
                   << ", but expecting it to be on " << gpuId << ". " << filename << ":" << lineno;
    }
  } else if (result == CUDA_ERROR_OUT_OF_MEMORY) {
    LOG(ERROR) << "CUDA out of memory error on gpu: " << gpuId << " during " << outOfMemDuringStr << ". " << filename
               << ":" << lineno;
    throw Rendering::OutOfGpuMemoryError("Cuda out of memory error on gpu: " + std::to_string(gpuId) +
                                         " - CUDA error code =" + std::to_string(result));
  } else {
    CHECK(result == CUDA_SUCCESS) << "CUDA error code=" << result << ": " << filename << ":" << lineno;
  }
}

}  // namespace QueryRenderer

#endif  // HAVE_CUDA
