#pragma once

#include <memory>
#include <unordered_set>

#include "GfxDriver/RenderError.h"
#include "QueryRenderer/Rendering/QueryFramebuffer.h"
#include "QueryRenderer/Rendering/Types.h"
#include "QueryRenderer/Scales/Types.h"
#include "QueryRenderer/Types.h"

namespace CudaMgr_Namespace {
class CudaMgr;
}

namespace QueryRenderer {

class QueryRenderCompositor;
class QueryRenderer;

namespace Impl {

class QueryRenderCompositorImpl {
 public:
  virtual ~QueryRenderCompositorImpl() {}

  size_t getWidth() const {
    CHECK(framebuffer_);
    return framebuffer_->getWidth();
  }

  size_t getHeight() const {
    CHECK(framebuffer_);
    return framebuffer_->getHeight();
  }

  size_t getNumSamples() const {
    CHECK(framebuffer_);
    return framebuffer_->getNumSamples();
  }

  bool doHitTest() const {
    CHECK(framebuffer_);
    return framebuffer_->doHitTest();
  }

  bool doDepthTest() const {
    CHECK(framebuffer_);
    return framebuffer_->doDepthTest();
  }

  bool doStencil() const {
    CHECK(framebuffer_);
    return framebuffer_->doStencil();
  }

  const GfxDriver::DeviceContext& getDeviceContext() const {
    CHECK(framebuffer_);
    return framebuffer_->getDeviceContext();
  }

  QueryFramebuffer* getFramebuffer() const { return framebuffer_.get(); }

  std::shared_ptr<unsigned char> readColorBuffer(size_t start_x = 0,
                                                 size_t start_y = 0,
                                                 int width = -1,
                                                 int height = -1) {
    CHECK(framebuffer_);
    return framebuffer_->readColorBuffer(start_x, start_y, width, height);
  }

  std::shared_ptr<unsigned int> readRowIdBuffer(const bool least_significant_bits = true,
                                                size_t start_x = 0,
                                                size_t start_y = 0,
                                                int width = -1,
                                                int height = -1) {
    CHECK(framebuffer_);
    return framebuffer_->readRowIdBuffer(
        least_significant_bits, start_x, start_y, width, height);
  }

  std::shared_ptr<int> readTableIdBuffer(size_t start_x = 0,
                                         size_t start_y = 0,
                                         int width = -1,
                                         int height = -1) {
    CHECK(framebuffer_);
    return framebuffer_->readTableIdBuffer(start_x, start_y, width, height);
  }

  void copyRowIdBufferToPbo(QueryIdMapPixelBufferUIntShPtr& pbo,
                            const bool least_significant_bits) {
    CHECK(framebuffer_);
    framebuffer_->copyRowIdBufferToPbo(pbo, least_significant_bits);
  }

  void copyTableIdBufferToPbo(QueryIdMapPixelBufferIntShPtr& pbo) {
    CHECK(framebuffer_);
    framebuffer_->copyTableIdBufferToPbo(pbo);
  }

  virtual GfxDriver::Texture2d* createFboTexture2d(
      const std::string& resource_tracking_string,
      const GfxDriver::DeviceContext& device_ctx,
      FboAttachment texture_type) = 0;

  virtual void registerAccumulatorTexture(GfxDriver::Texture2d* tex,
                                          size_t accumulator_index,
                                          size_t num_textures_in_array) = 0;

  virtual void unregisterAccumulatorTexture(const GfxDriver::Texture2d* tex,
                                            size_t accumulator_index) = 0;

  virtual void unregisterAllAccumulatorTextures() = 0;

  void resize(size_t width, size_t height) {
    CHECK(framebuffer_);
    resizeImpl(width, height);
    framebuffer_->resize(width, height);
  }

  virtual void render(const QueryRendererContext& ctx,
                      const std::set<GpuId>& used_gpus,
                      PerPassGpuCBFunc per_pass_gpu_override_cb,
                      PassCompleteCBFunc pass_complete_override_cb) = 0;

  virtual GfxDriver::Texture2dArray* getAccumulationTextureArrayPtr() = 0;

 protected:
  QueryRenderCompositorImpl(const GlobalRenderContext& global_context,
                            const CudaMgr_Namespace::CudaMgr* cuda_mgr,
                            const GfxDriver::DeviceContext& device_ctx,
                            const size_t num_samples,
                            const bool do_hit_test,
                            const bool do_depth_test,
                            const bool do_stencil)
      : global_context_(global_context), framebuffer_(nullptr) {
    framebuffer_ = std::make_shared<QueryFramebuffer>(
        device_ctx, do_hit_test, do_depth_test, do_stencil, num_samples);
  }
  const GlobalRenderContext& global_context_;
  QueryFramebufferShPtr framebuffer_;

  virtual void resizeImpl(size_t width, size_t height) = 0;

  friend class QueryRenderCompositor;
};

}  //  namespace Impl

class QueryRenderCompositor {
 public:
  QueryRenderCompositor(const GlobalRenderContext& global_context,
                        const CudaMgr_Namespace::CudaMgr* cuda_mgr,
                        const GfxDriver::DeviceContext& device_ctx,
                        const size_t num_samples,
                        const bool do_hit_test,
                        const bool do_depth_test,
                        const bool do_stencil);

  ~QueryRenderCompositor();

  size_t getWidth() const;
  size_t getHeight() const;
  size_t getNumSamples() const;
  bool doHitTest() const;
  bool doDepthTest() const;
  bool doStencil() const;
  const GfxDriver::DeviceContext& getDeviceContext() const;
  QueryFramebuffer* getFramebuffer() const;

  void resize(size_t width, size_t height);

  QueryFramebuffer* render(const QueryRendererContext& ctx,
                           const std::set<GpuId>& used_gpus,
                           PerPassGpuCBFunc per_pass_gpu_override_cb = nullptr,
                           PassCompleteCBFunc pass_complete_override_cb = nullptr);

  std::shared_ptr<unsigned char> readColorBuffer(size_t start_x = 0,
                                                 size_t start_y = 0,
                                                 int width = -1,
                                                 int height = -1);

  std::shared_ptr<unsigned int> readRowIdBuffer(const bool least_significant_bits = true,
                                                size_t start_x = 0,
                                                size_t start_y = 0,
                                                int width = -1,
                                                int height = -1);

  std::shared_ptr<int> readTableIdBuffer(size_t start_x = 0,
                                         size_t start_y = 0,
                                         int width = -1,
                                         int height = -1);

  void copyRowIdBufferToPbo(QueryIdMapPixelBufferUIntShPtr& pbo,
                            const bool least_significant_bits = true);
  void copyTableIdBufferToPbo(QueryIdMapPixelBufferIntShPtr& pbo);

  GfxDriver::Texture2d* createFboTexture2d(const std::string& resource_tracking_string,
                                           const GfxDriver::DeviceContext& device_ctx,
                                           FboAttachment texture_type);

  void registerAccumulatorTexture(GfxDriver::Texture2d* tex,
                                  size_t accumulator_index,
                                  size_t num_texturesIn_array);

  void unregisterAccumulatorTexture(const GfxDriver::Texture2d* tex,
                                    size_t accumulator_index);
  void unregisterAllAccumulatorTextures();

  GfxDriver::Texture2dArray* getAccumulationTextureArrayPtr();

 private:
  std::unique_ptr<Impl::QueryRenderCompositorImpl> impl_;
};

}  // namespace QueryRenderer
