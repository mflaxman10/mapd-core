#include "QueryRenderer/Rendering/TextureTransferContext.h"

#ifdef HAVE_CUDA
#include "QueryRenderer/Rendering/GL/GLTextureTransferContext.h"
#endif

namespace QueryRenderer {

std::unique_ptr<TextureTransferContext> TextureTransferContext::create(
    const CudaMgr_Namespace::CudaMgr* cuda_mgr,
    const gfx::DeviceContext& device_ctx) {
#ifdef HAVE_CUDA
  switch (device_ctx.getDriverType()) {
    case gfx::DriverType::kOpenGL:
      return std::make_unique<GLTextureTransferContext>(cuda_mgr, device_ctx);
    case gfx::DriverType::kVulkan:
      LOG(FATAL) << "Vulkan not supported by TextureTransferContext";
  }
  UNREACHABLE();
#else
  LOG(FATAL) << "TextureTransferContext not supported in Cuda disabled builds";
#endif
  return nullptr;
}

}  // namespace QueryRenderer
