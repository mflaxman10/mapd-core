#ifdef HAVE_CUDA
#include "GfxInterop/InteropMapper/Utils/CudaContextUtils.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxInterop/Utils/CudaErrorCheck.h"
#include "Logger/Logger.h"

namespace gfx {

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
