#include "QueryRenderer/Rendering/QueryRenderCompositor.h"

#include "GfxDriver/RenderError.h"
#ifdef HAVE_CUDA
#include "QueryRenderer/Rendering/GL/GLMultiGpuCompositor.h"
#endif

namespace QueryRenderer {

QueryRenderCompositor::QueryRenderCompositor(const GlobalRenderContext& global_context,
                                             const CudaMgr_Namespace::CudaMgr* cuda_mgr,
                                             const bool use_last_gpu) {
#ifdef HAVE_CUDA
  impl_ = std::make_unique<GLMultiGpuCompositor>(global_context, cuda_mgr, use_last_gpu);
#else
  CHECK(false) << "Multi-gpu compositing is not available in Cuda disabled builds";
#endif
}

QueryRenderCompositor::~QueryRenderCompositor() {}

const GfxDriver::DeviceContext& QueryRenderCompositor::getDeviceContext() const {
  return impl_->getDeviceContext();
}

QueryFramebuffer& QueryRenderCompositor::getFramebuffer() {
  return impl_->getFramebuffer();
}

void QueryRenderCompositor::prepareRenderTargets(
    uint32_t width,
    uint32_t height,
    const QueryRendererContext& render_context,
    const std::set<GpuId>& used_gpus) {
  CHECK(impl_);
  impl_->prepareRenderTargets(width, height, render_context, used_gpus);
}

void QueryRenderCompositor::purgeResourceCache() {
  CHECK(impl_);
  impl_->purgeResourceCache();
}

void QueryRenderCompositor::render(const QueryRendererContext& ctx,
                                   const std::set<GpuId>& used_gpus,
                                   PassCompleteCBFunc pass_complete_override_cb) {
  CHECK(impl_);
  impl_->render(ctx, used_gpus, pass_complete_override_cb);
}

GfxDriver::Texture2dArray* QueryRenderCompositor::getAccumulationTextureArrayPtr() {
  CHECK(impl_);
  return impl_->getAccumulationTextureArrayPtr();
}

}  // namespace QueryRenderer
