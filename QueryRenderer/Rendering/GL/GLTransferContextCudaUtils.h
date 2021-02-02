#pragma once

#include "GfxInterop/Utils/CudaErrorCheck.h"
#include "QueryRenderer/Rendering/GL/GLTextureTransferContext.h"

#if CUDA_VERSION < 10010
using namespace gl;  // note, we need to do this before importing from cudaGL.h
#endif               // CUDA_VERSION < 10010
#include <cudaGL.h>

namespace QueryRenderer {

class GLTextureTransferContext::CudaGLStateGuard {
 public:
  explicit CudaGLStateGuard(const gfx::DeviceContext& device_ctx,
                            const CUcontext& cuda_ctx);
  ~CudaGLStateGuard();

  void mapCudaResource(CUgraphicsResource& cuda_resource);
  void unmapAllCudaResources();

 private:
  const gfx::DeviceContext& device_ctx_;
  CUcontext cuda_ctx_;
  std::unordered_set<CUgraphicsResource> mapped_cuda_resources_;

  std::unique_ptr<CudaGLStateGuard> createGuardIfInactive(gfx::DeviceId gpu_id);
};

CUgraphicsResource init_cuda_graphics_resource(const GpuId gpu_id,
                                               const gfx::Texture2d* texture);

CUgraphicsResource init_cuda_graphics_resource(const GpuId gpu_id,
                                               const gfx::Texture2dArray* texture_array);

void destroy_cuda_graphics_resources(const GpuId gpu_id,
                                     CUgraphicsResource& cuda_resource);

}  // namespace QueryRenderer
