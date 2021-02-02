#include "QueryRenderer/Rendering/GL/GLTransferContextCudaUtils.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Drivers/GL/Resources/GLTexture2d.h"
#include "GfxDriver/Drivers/GL/Resources/GLTexture2dArray.h"

namespace QueryRenderer {

static const std::string kErrAppendStr = "GL compositing";

CUgraphicsResource init_cuda_graphics_resource(
    const GpuId gpu_id,
    const GLuint gl_texture_id,
    const gl::GLenum gl_target,
    unsigned int usage_flags = CU_GRAPHICS_REGISTER_FLAGS_NONE) {
  CUdevice cuda_device;

  CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&cuda_device), gpu_id);

  RUNTIME_EX_ASSERT(cuda_device == static_cast<int>(gpu_id),
                    "Invalid cuda context when registering a texture for GL "
                    "compositing. GL resource gpu id: " +
                        std::to_string(gpu_id) + " does not match cuda device id: " +
                        std::to_string(cuda_device) + ".");

  CUgraphicsResource resource;
  auto result = cuGraphicsGLRegisterImage(
      &resource, gl_texture_id, static_cast<GLenum>(gl_target), usage_flags);

  if (result == CUDA_ERROR_UNKNOWN || result == CUDA_ERROR_NOT_SUPPORTED) {
    throw gfx::OutOfGpuMemoryError(
        "Cuda error code=" + std::to_string(result) +
        ", CUDA_ERROR_UNKNOWN/CUDA_ERROR_NOT_SUPPORTED, possibly not enough gpu memory "
        "available on gpu " +
        std::to_string(gpu_id) + " for the requested texture id " +
        std::to_string(gl_texture_id) + ".");
  }

  CHECK_RENDER_CUDA_ERRORS_MEMCHECK(result, gpu_id, kErrAppendStr);

  return resource;
}

CUgraphicsResource init_cuda_graphics_resource(const GpuId gpu_id,
                                               const gfx::Texture2d* texture) {
  auto gl_texture_id = texture->getResourceHandle();
  auto gl_target = static_cast<const gfx::GL::GLTexture2d*>(texture)->getTarget();
  return init_cuda_graphics_resource(
      gpu_id, gl_texture_id, gl_target, CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
}

CUgraphicsResource init_cuda_graphics_resource(const GpuId gpu_id,
                                               const gfx::Texture2dArray* texture_array) {
  auto gl_texture_id = texture_array->getResourceHandle();
  auto gl_target =
      static_cast<const gfx::GL::GLTexture2dArray*>(texture_array)->getTarget();
  return init_cuda_graphics_resource(
      gpu_id, gl_texture_id, gl_target, CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
}

void destroy_cuda_graphics_resources(const GpuId gpu_id,
                                     CUgraphicsResource& cuda_resource) {
  CUdevice cuda_device{0};

  if (cuda_resource) {
    auto result = cuCtxGetDevice(&cuda_device);
    if (result != CUDA_ERROR_DEINITIALIZED && result != CUDA_ERROR_NOT_INITIALIZED) {
      CHECK_RENDER_CUDA_ERRORS(result, gpu_id);

      RUNTIME_EX_ASSERT(cuda_device == static_cast<int>(gpu_id),
                        "Invalid cuda context when unregistering a texture used for GL "
                        "compositing. GL resource gpu id: " +
                            std::to_string(gpu_id) + " does not match cuda device id: " +
                            std::to_string(cuda_device) + ".");

      CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
          cuGraphicsUnregisterResource(cuda_resource), gpu_id, kErrAppendStr);
    }
    cuda_resource = 0;
  }
}

GLTextureTransferContext::CudaGLStateGuard::CudaGLStateGuard(
    const gfx::DeviceContext& device_ctx,
    const CUcontext& cuda_ctx)
    : device_ctx_{device_ctx}, cuda_ctx_{cuda_ctx} {
  CHECK_RENDER_CUDA_ERRORS(cuCtxPushCurrent(cuda_ctx), device_ctx.getGpuId());
}

GLTextureTransferContext::CudaGLStateGuard::~CudaGLStateGuard() {
  unmapAllCudaResources();
  CHECK_RENDER_CUDA_ERRORS(cuCtxPopCurrent(0), device_ctx_.getGpuId());
}

std::unique_ptr<GLTextureTransferContext::CudaGLStateGuard>
GLTextureTransferContext::CudaGLStateGuard::createGuardIfInactive(gfx::DeviceId gpu_id) {
  CUdevice curr_dev;
  CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&curr_dev), gpu_id);
  if (curr_dev != static_cast<int>(gpu_id)) {
    return std::make_unique<CudaGLStateGuard>(device_ctx_, cuda_ctx_);
  } else {
    return nullptr;
  }
}

void GLTextureTransferContext::CudaGLStateGuard::mapCudaResource(
    CUgraphicsResource& cuda_resource) {
  if (mapped_cuda_resources_.find(cuda_resource) == mapped_cuda_resources_.end()) {
    const auto gpu_id = device_ctx_.getGpuId();
    std::unique_ptr<CudaGLStateGuard> new_guard = createGuardIfInactive(gpu_id);
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsMapResources(1, &cuda_resource, 0), gpu_id, kErrAppendStr);
    mapped_cuda_resources_.insert(cuda_resource);
  }
}

void GLTextureTransferContext::CudaGLStateGuard::unmapAllCudaResources() {
  const auto gpu_id = device_ctx_.getGpuId();
  std::unique_ptr<CudaGLStateGuard> new_guard = createGuardIfInactive(gpu_id);
  gfx::DeviceContext::ContextGuard gfx_guard(&device_ctx_, true);
  for (auto resource : mapped_cuda_resources_) {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsUnmapResources(1, &resource, 0), gpu_id, kErrAppendStr);
  }
  mapped_cuda_resources_.clear();
}
}  // namespace QueryRenderer
