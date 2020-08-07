#pragma once

#ifdef HAVE_CUDA
#include <cuda.h>

#include "QueryRenderer/Types.h"

namespace QueryRenderer {

void checkRenderCudaErrors(const CUresult result,
                           const GpuId gpu_id,
                           const char* file_name,
                           const int line_no);

#define CHECK_RENDER_CUDA_ERRORS(result, gpu_id) \
  checkRenderCudaErrors(result, gpu_id, __FILE__, __LINE__);

#define CHECK_RENDER_CUDA_ERRORS_MEMCHECK(result, gpu_id, out_of_mem_err_str)        \
  try {                                                                              \
    checkRenderCudaErrors(result, gpu_id, __FILE__, __LINE__);                       \
  } catch (gfx::OutOfGpuMemoryError & err) {                                         \
    LOG(ERROR) << err.what() << " during " << out_of_mem_err_str << ". " << __FILE__ \
               << ":" << __LINE__;                                                   \
    throw err;                                                                       \
  }

}  // namespace QueryRenderer

#endif  // HAVE_CUDA
