#pragma once

#ifdef HAVE_CUDA
#include <cuda.h>

#include "GfxDriver/Types.h"

namespace gfx {

struct CudaContextUtils {
  /**
   * validates that the currently active cuda context matches an expected renderer device
   * context. Returns current active cuda context.
   */
  static CUcontext validateActiveCudaContext(const DeviceContext& expected_device_ctx);

  /**
   * validates that the currently active cuda context matches an expected renderer device
   * context.
   */
  static void validateActiveCudaContext(const DeviceContext& expected_device_ctx,
                                        CUcontext expected_cuda_ctx);
};

}  // namespace gfx

#endif  // HAVE_CUDA
