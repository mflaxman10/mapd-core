#ifdef HAVE_CUDA
#include "GfxInterop/InteropMapper/Utils/CudaContextUtils.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxInterop/Utils/CudaErrorCheck.h"
#include "Logger/Logger.h"

namespace gfx {

CudaContextGuard::CudaContextGuard(CUcontext cuda_context_to_make_active,
                                   const DeviceContext& paired_device_context)
    : paired_device_context_(paired_device_context), is_cuda_valid_(false) {
  auto result = cuCtxPushCurrent(cuda_context_to_make_active);
  if (result != CUDA_ERROR_DEINITIALIZED && result != CUDA_ERROR_NOT_INITIALIZED) {
    // verify that cuda's not being shut down. It's possible this context guard is created
    // during program shutdown of somekind, and therefore cuda could already be in
    // shutdown mode, tho this fail-safe check may not be necessary anymore with better
    // shutdown order control introduced in late 2019/early 2020.
    CHECK_RENDER_CUDA_ERRORS(result, paired_device_context_.getGpuId());
    is_cuda_valid_ = true;
  }
}

CudaContextGuard::~CudaContextGuard() {
  if (is_cuda_valid_) {
    auto result = cuCtxPopCurrent(nullptr);
    if (result != CUDA_ERROR_DEINITIALIZED && result != CUDA_ERROR_NOT_INITIALIZED) {
      CHECK_RENDER_CUDA_ERRORS(result, paired_device_context_.getGpuId());
    }
  }
}

CUcontext CudaContextUtils::validateActiveCudaContext(
    const DeviceContext& expected_device_ctx) {
  CUcontext cuda_context;
  CUdevice cuda_device;
  CUuuid cuda_device_uuid;

  CHECK_RENDER_CUDA_ERRORS(cuCtxGetCurrent(&cuda_context),
                           expected_device_ctx.getGpuId());
  CHECK(cuda_context);

  CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&cuda_device), expected_device_ctx.getGpuId());
  CHECK_RENDER_CUDA_ERRORS(cuDeviceGetUuid(&cuda_device_uuid, cuda_device),
                           expected_device_ctx.getGpuId());
  CHECK_EQ(omnisci::UUID(cuda_device_uuid.bytes), expected_device_ctx.getGpuUUID());

  return cuda_context;
}

void CudaContextUtils::validateActiveCudaContext(const DeviceContext& expected_device_ctx,
                                                 CUcontext expected_cuda_ctx) {
  auto current_cuda_context = validateActiveCudaContext(expected_device_ctx);
  CHECK_EQ(current_cuda_context, expected_cuda_ctx);
}

}  // namespace gfx

#endif  // HAVE_CUDA
