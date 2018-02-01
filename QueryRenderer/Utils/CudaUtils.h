#ifndef QUERYRENDERER_CUDAUTILS_H_
#define QUERYRENDERER_CUDAUTILS_H_

#ifdef HAVE_CUDA
#include "../Types.h"
#include <cuda.h>
#include <string>

namespace QueryRenderer {

void checkRenderCudaErrors(const CUresult result, const GpuId gpuId, const char* filename, const int lineno);

#define CHECK_RENDER_CUDA_ERRORS(result, gpuid) checkRenderCudaErrors(result, gpuid, __FILE__, __LINE__);

#define CHECK_RENDER_CUDA_ERRORS_MEMCHECK(result, gpuid, outofmem_errstr)                             \
  try {                                                                                               \
    checkRenderCudaErrors(result, gpuid, __FILE__, __LINE__);                                         \
  } catch (::Rendering::OutOfGpuMemoryError & err) {                                                  \
    LOG(ERROR) << err.what() << " during " << outofmem_errstr << ". " << __FILE__ << ":" << __LINE__; \
    throw err;                                                                                        \
  }

}  // namespace QueryRenderer

#endif  // HAVE_CUDA

#endif  // QUERYRENDERER_CUDAUTILS_H_
