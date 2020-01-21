#pragma once

#include <map>
#include <memory>

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/member.hpp>
#include <boost/multi_index/random_access_index.hpp>
#include <boost/multi_index/tag.hpp>
#include <boost/multi_index_container.hpp>

#define EGL_EGLEXT_PROTOTYPES  // for EGL extensions
#include <EGL/egl.h>
#include <EGL/eglext.h>

#include "CudaMgr/CudaMgr.h"
#include "QueryRenderer/PerGpuData.h"
#include "QueryRenderer/Rendering/QueryRenderCompositor.h"
#include "QueryRenderer/Scales/Types.h"

#ifndef HAVE_CUDA
typedef int CUgraphicsResource;
#endif  // HAVE_CUDA

namespace QueryRenderer {
namespace Impl {
namespace EGL {

class EglQueryRenderCompositorImpl : public QueryRenderCompositorImpl {
 public:
  struct CudaStateGuard {
    const GfxDriver::DeviceContext& device_ctx;
    CUcontext cuda_ctx;
    std::unordered_set<CUgraphicsResource> mapped_cuda_resources;

    CudaStateGuard(EglQueryRenderCompositorImpl* curr_compositor);
    CudaStateGuard(const GfxDriver::DeviceContext& device_ctx, const CUcontext& cuda_ctx);
    ~CudaStateGuard();

    void mapCudaResource(CUgraphicsResource& cuda_resource);
    void mapCudaResources(std::vector<CUgraphicsResource>& cuda_resources);
    void unmapCudaResource(CUgraphicsResource& cuda_resource);
    void unmapAllCudaResources();
  };

  EglQueryRenderCompositorImpl(const GlobalRenderContext& global_context,
                               const CudaMgr_Namespace::CudaMgr* cuda_mgr,
                               const GfxDriver::DeviceContext& device_ctx,
                               const size_t num_samples,
                               const bool do_hit_test,
                               const bool do_depth_test,
                               const bool do_stencil);
  ~EglQueryRenderCompositorImpl() override;

  GfxDriver::resource_ptr<GfxDriver::Texture2d> createFboTexture2d(
      const std::string& resource_tracking_string,
      const GfxDriver::DeviceContext& device_ctx,
      FboAttachment texture_type) final;

  void registerAccumulatorTexture(GfxDriver::Texture2d* tex,
                                  size_t accumulator_index,
                                  size_t num_textures_in_array) final;

  void unregisterAccumulatorTexture(const GfxDriver::Texture2d* tex,
                                    size_t accumulator_index) final;
  void unregisterAllAccumulatorTextures() final;

  void render(const QueryRendererContext& ctx,
              const std::set<GpuId>& used_gpus,
              PerPassGpuCBFunc per_pass_gpu_override_cb,
              PassCompleteCBFunc pass_complete_override_cb) final;

  GfxDriver::Texture2dArray* getAccumulationTextureArrayPtr() final {
    return accumulation_texture_array_.get();
  }

 private:
  static const int max_accum_colors;

  void resizeImpl(size_t width, size_t height) final;
  void initAccumResources(size_t width, size_t height, size_t depth);
  void cleanupAccumResources();
  void initResources();

  void postPassPerGpuCB(const GfxDriver::DeviceContext& src_device_ctx,
                        QueryFramebuffer& framebuffer,
                        const size_t width,
                        const size_t height,
                        const bool do_hit_test,
                        const bool do_depth_test,
                        const int pass_count,
                        ScaleAccumRender* accum_renderer,
                        const int accumulator_count);

  void compositePass(const std::set<GpuId>& render_used_gpus,
                     const std::set<GpuId>& pass_used_gpus,
                     const size_t width,
                     const size_t height,
                     const bool do_hit_test,
                     const bool do_depth_test,
                     const int pass_count,
                     ScaleAccumRender* accum_renderer);

  GpuId start_gpu_id_;
  const CudaMgr_Namespace::CudaMgr* cuda_mgr_;

  const GfxDriver::DeviceContext& device_ctx_;

  GfxDriver::MaterialUqPtr compositor_material_;

  std::vector<GfxDriver::resource_ptr<GfxDriver::Texture2dArray>> rgba_texture_arrays_;
  std::vector<CUgraphicsResource> rgba_resources_;

  GfxDriver::resource_ptr<GfxDriver::Texture2dArray> id1A_texture_array_;
  CUgraphicsResource id1A_resource_;

  GfxDriver::resource_ptr<GfxDriver::Texture2dArray> id1B_texture_array_;
  CUgraphicsResource id1B_resource_;

  GfxDriver::resource_ptr<GfxDriver::Texture2dArray> id2_texture_array_;
  CUgraphicsResource id2_resource_;

  GfxDriver::MaterialUqPtr accumulator_material_;
  GfxDriver::resource_ptr<GfxDriver::Texture2dArray> accumulation_texture_array_;
  GfxDriver::resource_ptr<GfxDriver::Texture2dArray> accumulation_copy_texture_array_;
  CUgraphicsResource accumulation_copy_resource_;

  struct ConsumedResource {
    GfxDriver::Texture2d* texture;
    CUgraphicsResource texture_cuda_resource;

    ConsumedResource() : texture(nullptr), texture_cuda_resource(0) {}
    ConsumedResource(GfxDriver::Texture2d* tex) : texture(tex) {}

    void set(GfxDriver::Texture2d* tex) { texture = tex; }

    void empty() {
      texture = nullptr;
      CHECK(texture_cuda_resource == 0)
          << "Texture resource emptied but hasn't had it's cuda resource cleared.";
      texture_cuda_resource = 0;
    }

    bool isEmpty() { return (texture == nullptr); }
  };

  struct UpdateCudaResource {
    UpdateCudaResource(CUgraphicsResource& resource) : new_cuda_resource(resource) {}
    UpdateCudaResource(CUgraphicsResource&& resource) : new_cuda_resource(resource) {}
    void operator()(ConsumedResource& resource) {
      CHECK(!resource.texture_cuda_resource);
      resource.texture_cuda_resource = new_cuda_resource;
    }

   private:
    CUgraphicsResource new_cuda_resource;
  };

  struct inorder {};
  typedef ::boost::multi_index_container<
      ConsumedResource,
      ::boost::multi_index::indexed_by<
          // hashed on resource pointer
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::member<ConsumedResource,
                                           GfxDriver::Texture2d*,
                                           &ConsumedResource::texture>>,
          ::boost::multi_index::random_access<::boost::multi_index::tag<inorder>>>>
      ConsumedResourceMap;

  struct ConsumedResources {
    ConsumedResources()
        : id1A_blit_resource(0), id1B_blit_resource(0), id2_blit_resource(0) {}
    ConsumedResourceMap rgba_textures;
    ConsumedResourceMap id1A_textures;
    ConsumedResourceMap id1B_textures;
    ConsumedResourceMap id2_textures;
    // TODO(croot): support depth

    std::vector<ConsumedResource> accum_textures;

    std::vector<CUgraphicsResource> rgba_samples_resources;
    CUgraphicsResource id1A_blit_resource;
    CUgraphicsResource id1B_blit_resource;
    CUgraphicsResource id2_blit_resource;
  };
  bool rebuild_cuda_consumed_resources_;

  std::map<GpuId, ConsumedResources> consumed_resources_;

  CudaStateGuard* rndr_cuda_state_guard_;

  PerPassGpuCBFunc per_pass_gpu_override_cb_;
  PassCompleteCBFunc pass_complete_override_cb_;
  const RootPerGpuDataMap* qrm_per_gpu_data_;

  friend class ::QueryRenderer::QueryRenderCompositor;
  friend struct ActiveRendererGuard;
};

}  // namespace EGL
}  // namespace Impl
}  // namespace QueryRenderer
