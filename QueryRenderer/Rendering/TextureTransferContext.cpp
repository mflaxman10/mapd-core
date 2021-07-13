#include "QueryRenderer/Rendering/TextureTransferContext.h"

#ifdef HAVE_CUDA
#include "QueryRenderer/Rendering/GL/GLTextureTransferContext.h"
#ifdef HAVE_VULKAN
#include "QueryRenderer/Rendering/Vulkan/VulkanTextureTransferContext.h"
#endif  // HAVE_VULKAN
#endif  // HAVE_CUDA

namespace QueryRenderer {

std::unique_ptr<TextureTransferContext> TextureTransferContext::create(
    const GlobalRenderContext& global_ctx,
    const CudaMgr_Namespace::CudaMgr* cuda_mgr,
    const gfx::DeviceContext& device_ctx,
    std::string_view name) {
#ifdef HAVE_CUDA
  switch (device_ctx.getDriverType()) {
    case gfx::DriverType::kOpenGL:
      return std::make_unique<GLTextureTransferContext>(
          global_ctx, cuda_mgr, device_ctx, name);
#ifdef HAVE_VULKAN
    case gfx::DriverType::kVulkan:
      return std::make_unique<VulkanTextureTransferContext>(
          global_ctx, cuda_mgr, device_ctx, name);
#else
    case gfx::DriverType::kVulkan:
      LOG(FATAL) << "Vulkan unsupported in this build";
#endif
  }
  UNREACHABLE();
#else
  LOG(FATAL) << "TextureTransferContext not supported in Cuda disabled builds";
#endif
  return nullptr;
}

}  // namespace QueryRenderer
