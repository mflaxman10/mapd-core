#ifndef QUERYRENDERER_CUDAUTILS_H_
#define QUERYRENDERER_CUDAUTILS_H_

#ifdef HAVE_CUDA
#include "../Types.h"
#include <cuda.h>
#include <string>

namespace QueryRenderer {

void checkCudaErrors(CUresult result,
                     const char* filename,
                     int lineno,
                     const GpuId gpuId,
                     const std::string& outOfMemDuringStr = "rendering");

}  // namespace QueryRenderer

#endif  // HAVE_CUDA

#endif  // QUERYRENDERER_CUDAUTILS_H_
