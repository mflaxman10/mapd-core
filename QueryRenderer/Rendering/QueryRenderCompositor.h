#pragma once

#include <memory>

#include "QueryRenderer/Rendering/QueryFramebuffer.h"
#include "QueryRenderer/Rendering/Types.h"
#include "QueryRenderer/Types.h"
#include "Shared/Logger.h"

namespace CudaMgr_Namespace {
class CudaMgr;
}

namespace QueryRenderer {

/**
 * QueryRenderCompositorImpl
 *
 * Implementation base class for a compositor. This structure is a vestige of
 * once having compositors for both EGL and GLX. With GLX gone the impl layer
 * is not necessary. It should be removed once the pipeline and command support
 * are in place and we only need separate GL and Vulkan implementations of the
 * transfer context
 *
 * See function comments for GLMultiGpuCompositor for API usage
 **/
class QueryRenderCompositorImpl {
 public:
  virtual ~QueryRenderCompositorImpl() = default;

  virtual const gfx::DeviceContext& getDeviceContext() const = 0;
  virtual QueryFramebuffer& getFramebuffer() = 0;

  virtual void prepareRenderTargets(uint32_t width,
                                    uint32_t height,
                                    const QueryRendererContext& render_context,
                                    const std::set<GpuId>& used_gpus) = 0;

  virtual void purgeResourceCache() = 0;

  virtual void render(const QueryRendererContext& ctx,
                      const std::set<GpuId>& used_gpus,
                      PassCompleteCBFunc pass_complete_callback) = 0;

  virtual gfx::Texture2dArray* getAccumulationTextureArrayPtr() = 0;
};

/**
 * QueryRenderCompositor
 *
 * Instance class for a multi-gpu compositor. Responsible for combining the
 * framebuffer results from a multi-gpu render into a single framebuffer as
 * if the render was performed on a single GPU. It must handle standard RGBA,
 * ID buffers for hit-testing, and combining accumulation results correctly
 * in the case of accumulation rendering.
 *
 * There is only one instance of the Impl class - the GLMultiGpuCompositor.
 * Once the remaining OpenGL specific aspects of that class are replaced with
 * pipeline and command APIs, the classes in this file can be removed
 *
 * See function comments for GLMultiGpuCompositor for API usage
 **/
class QueryRenderCompositor {
 public:
  QueryRenderCompositor(const GlobalRenderContext& global_context,
                        const CudaMgr_Namespace::CudaMgr* cuda_mgr,
                        const bool use_last_gpu);

  ~QueryRenderCompositor();

  const gfx::DeviceContext& getDeviceContext() const;
  QueryFramebuffer& getFramebuffer();

  void prepareRenderTargets(uint32_t width,
                            uint32_t height,
                            const QueryRendererContext& render_context,
                            const std::set<GpuId>& used_gpus);

  void purgeResourceCache();

  void render(const QueryRendererContext& ctx,
              const std::set<GpuId>& used_gpus,
              PassCompleteCBFunc pass_complete_override_cb = nullptr);

  gfx::Texture2dArray* getAccumulationTextureArrayPtr();

 private:
  std::unique_ptr<QueryRenderCompositorImpl> impl_;
};

}  // namespace QueryRenderer
