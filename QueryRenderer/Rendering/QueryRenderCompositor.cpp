#include "QueryRenderer/Rendering/QueryRenderCompositor.h"

#include "GfxDriver/RenderError.h"
#include "QueryRenderer/Rendering/egl/EglQueryRenderCompositorImpl.h"

namespace QueryRenderer {

QueryRenderCompositor::QueryRenderCompositor(const GlobalRenderContext& global_context,
                                             const CudaMgr_Namespace::CudaMgr* cuda_mgr,
                                             const GfxDriver::DeviceContext& device_ctx,
                                             const size_t num_samples,
                                             const bool do_hit_test,
                                             const bool do_depth_test,
                                             const bool do_stencil) {
  impl_ = std::make_unique<Impl::EGL::EglQueryRenderCompositorImpl>(global_context,
                                                                    cuda_mgr,
                                                                    device_ctx,
                                                                    num_samples,
                                                                    do_hit_test,
                                                                    do_depth_test,
                                                                    do_stencil);
}

QueryRenderCompositor::~QueryRenderCompositor() {}

size_t QueryRenderCompositor::getWidth() const {
  CHECK(impl_);
  return impl_->getWidth();
}

size_t QueryRenderCompositor::getHeight() const {
  CHECK(impl_);
  return impl_->getHeight();
}

size_t QueryRenderCompositor::getNumSamples() const {
  CHECK(impl_);
  return impl_->getNumSamples();
}

bool QueryRenderCompositor::doHitTest() const {
  CHECK(impl_);
  return impl_->doHitTest();
}

bool QueryRenderCompositor::doDepthTest() const {
  CHECK(impl_);
  return impl_->doDepthTest();
}

bool QueryRenderCompositor::doStencil() const {
  CHECK(impl_);
  return impl_->doStencil();
}

const GfxDriver::DeviceContext& QueryRenderCompositor::getDeviceContext() const {
  CHECK(impl_);
  return impl_->getDeviceContext();
}

QueryFramebuffer* QueryRenderCompositor::getFramebuffer() const {
  CHECK(impl_);
  return impl_->getFramebuffer();
}

void QueryRenderCompositor::resize(size_t width, size_t height) {
  CHECK(impl_);
  impl_->resize(width, height);
}

QueryFramebuffer* QueryRenderCompositor::render(
    const QueryRendererContext& ctx,
    const std::set<GpuId>& used_gpus,
    PerPassGpuCBFunc per_pass_gpu_override_cb,
    PassCompleteCBFunc pass_complete_override_cb) {
  CHECK(impl_);
  impl_->render(ctx, used_gpus, per_pass_gpu_override_cb, pass_complete_override_cb);
  return impl_->getFramebuffer();
}

std::shared_ptr<unsigned char> QueryRenderCompositor::readColorBuffer(size_t start_x,
                                                                      size_t start_y,
                                                                      int width,
                                                                      int height) {
  CHECK(impl_);
  return impl_->readColorBuffer(start_x, start_y, width, height);
}

std::shared_ptr<unsigned int> QueryRenderCompositor::readRowIdBuffer(
    const bool least_significant_bits,
    size_t start_x,
    size_t start_y,
    int width,
    int height) {
  CHECK(impl_);
  return impl_->readRowIdBuffer(least_significant_bits, start_x, start_y, width, height);
}

std::shared_ptr<int> QueryRenderCompositor::readTableIdBuffer(size_t start_x,
                                                              size_t start_y,
                                                              int width,
                                                              int height) {
  CHECK(impl_);
  return impl_->readTableIdBuffer(start_x, start_y, width, height);
}

void QueryRenderCompositor::copyRowIdBufferToPbo(QueryIdMapPixelBufferUIntShPtr& pbo,
                                                 const bool least_significant_bits) {
  CHECK(impl_);
  return impl_->copyRowIdBufferToPbo(pbo, least_significant_bits);
}

void QueryRenderCompositor::copyTableIdBufferToPbo(QueryIdMapPixelBufferIntShPtr& pbo) {
  CHECK(impl_);
  return impl_->copyTableIdBufferToPbo(pbo);
}

GfxDriver::resource_ptr<GfxDriver::Texture2d> QueryRenderCompositor::createFboTexture2d(
    const std::string& resource_tracking_string,
    const GfxDriver::DeviceContext& device_ctx,
    FboAttachment texture_type) {
  return impl_->createFboTexture2d(resource_tracking_string, device_ctx, texture_type);
}

void QueryRenderCompositor::registerAccumulatorTexture(GfxDriver::Texture2d* tex,
                                                       size_t accumulator_index,
                                                       size_t num_textures_in_array) {
  CHECK(impl_);
  return impl_->registerAccumulatorTexture(tex, accumulator_index, num_textures_in_array);
}

void QueryRenderCompositor::unregisterAccumulatorTexture(const GfxDriver::Texture2d* tex,
                                                         size_t accumulator_index) {
  CHECK(impl_);
  return impl_->unregisterAccumulatorTexture(tex, accumulator_index);
}

void QueryRenderCompositor::unregisterAllAccumulatorTextures() {
  CHECK(impl_);
  return impl_->unregisterAllAccumulatorTextures();
}

GfxDriver::Texture2dArray* QueryRenderCompositor::getAccumulationTextureArrayPtr() {
  CHECK(impl_);
  return impl_->getAccumulationTextureArrayPtr();
}

}  // namespace QueryRenderer
