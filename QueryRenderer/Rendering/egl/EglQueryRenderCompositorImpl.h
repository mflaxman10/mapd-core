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
    std::unordered_set<CUgraphicsResource> mapped_cuda_rsrcs;

    CudaStateGuard(EglQueryRenderCompositorImpl* curr_compositor);
    CudaStateGuard(const GfxDriver::DeviceContext& device_ctx, const CUcontext& cuda_ctx);
    ~CudaStateGuard();

    void mapCudaRsrc(CUgraphicsResource& cuda_rsrc);
    void mapCudaRsrcs(std::vector<CUgraphicsResource>& cuda_rsrcs);
    void unmapCudaRsrc(CUgraphicsResource& cuda_rsrc);
    void unmapAllCudaRsrcs();
  };

  EglQueryRenderCompositorImpl(const GlobalRenderContext& global_context,
                               const CudaMgr_Namespace::CudaMgr* cuda_mgr,
                               const GfxDriver::DeviceContext& device_ctx,
                               const size_t num_samples,
                               const bool do_hit_test,
                               const bool do_depth_test,
                               const bool do_stencil);
  ~EglQueryRenderCompositorImpl() override;

  GfxDriver::Texture2d* createFboTexture2d(const std::string& resource_tracking_string,
                                           const GfxDriver::DeviceContext& device_ctx,
                                           FboAttachment tex_type) final;

  void registerAccumulatorTexture(GfxDriver::Texture2d* tex,
                                  size_t accum_idx,
                                  size_t num_textures_in_array) final;

  void unregisterAccumulatorTexture(const GfxDriver::Texture2d* tex,
                                    size_t accum_idx) final;
  void unregisterAllAccumulatorTextures() final;

  void render(const QueryRendererContext& ctx,
              const std::set<GpuId>& used_gpus,
              PerPassGpuCBFunc per_pass_gpu_override_cb,
              PassCompleteCBFunc pass_complete_override_cb) final;

  GfxDriver::Texture2dArray* getAccumulationTextureArrayPtr() final {
    return accumulation_texture_array_;
  }

 private:
  static const int max_accum_colors;

  void resizeImpl(size_t width, size_t height) final;
  void _initAccumResources(size_t width, size_t height, size_t depth);
  void _cleanupAccumResources();
  void _initResources();

  void postPassPerGpuCB(const GfxDriver::DeviceContext& src_device_ctx,
                        QueryFramebuffer& framebuffer,
                        const size_t width,
                        const size_t height,
                        const bool do_hit_test,
                        const bool do_depth_test,
                        const int pass_cnt,
                        ScaleAccumRender* accum_renderer,
                        const int accumulator_cnt);

  void compositePass(const std::set<GpuId>& render_used_gpus,
                     const std::set<GpuId>& pass_used_gpus,
                     const size_t width,
                     const size_t height,
                     const bool do_hit_test,
                     const bool do_depth_test,
                     const int pass_cnt,
                     ScaleAccumRender* accum_renderer);

  GpuId start_gpu_id_;
  const CudaMgr_Namespace::CudaMgr* cuda_mgr_;

  const GfxDriver::DeviceContext& device_ctx_;

  GfxDriver::MaterialUqPtr compositor_material_;

  std::vector<GfxDriver::Texture2dArray*> rgba_texture_arrays_;
  std::vector<CUgraphicsResource> rgba_rsrcs_;

  GfxDriver::Texture2dArray* id1A_texture_array_;
  CUgraphicsResource id1A_rsrc_;

  GfxDriver::Texture2dArray* id1B_texture_array_;
  CUgraphicsResource id1B_rsrc_;

  GfxDriver::Texture2dArray* id2_texture_array_;
  CUgraphicsResource id2_rsrc_;

  GfxDriver::MaterialUqPtr accumulator_material_;
  GfxDriver::Texture2dArray* accumulation_texture_array_;
  GfxDriver::Texture2dArray* accumulation_cp_texture_array_;
  CUgraphicsResource accumulation_cp_rsrc_;

  struct ConsumedRsrc {
    GfxDriver::Texture2d* tex;
    CUgraphicsResource tex_cuda_rsrc;

    ConsumedRsrc() : tex(nullptr), tex_cuda_rsrc(0) {}
    ConsumedRsrc(GfxDriver::Texture2d* tx) : tex(tx) {}

    void set(GfxDriver::Texture2d* tx) { tex = tx; }

    void empty() {
      tex = nullptr;
      CHECK(tex_cuda_rsrc == 0)
          << "Texture rsrc emptied but hasn't had it's cuda resource cleared.";
      tex_cuda_rsrc = 0;
    }

    bool isEmpty() { return (tex == nullptr); }
  };

  struct UpdateCudaRsrc {
    UpdateCudaRsrc(CUgraphicsResource& rsrc) : new_cuda_rsrc(rsrc) {}
    UpdateCudaRsrc(CUgraphicsResource&& rsrc) : new_cuda_rsrc(rsrc) {}
    void operator()(ConsumedRsrc& rsrc) {
      CHECK(!rsrc.tex_cuda_rsrc);
      rsrc.tex_cuda_rsrc = new_cuda_rsrc;
    }

   private:
    CUgraphicsResource new_cuda_rsrc;
  };

  struct inorder {};
  typedef ::boost::multi_index_container<
      ConsumedRsrc,
      ::boost::multi_index::indexed_by<
          // hashed on resource pointer
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::
                  member<ConsumedRsrc, GfxDriver::Texture2d*, &ConsumedRsrc::tex>>,
          ::boost::multi_index::random_access<::boost::multi_index::tag<inorder>>>>
      ConsumedRsrcMap;

  struct ConsumedResources {
    ConsumedResources() : id1A_blit_rsrc(0), id1B_blit_rsrc(0), id2_blit_rsrc(0) {}
    ConsumedRsrcMap rgba_textures;
    ConsumedRsrcMap id1A_textures;
    ConsumedRsrcMap id1B_textures;
    ConsumedRsrcMap id2_textures;
    // TODO(croot): support depth

    std::vector<ConsumedRsrc> accum_textures;

    std::vector<CUgraphicsResource> rgba_samples_rsrcs;
    CUgraphicsResource id1A_blit_rsrc;
    CUgraphicsResource id1B_blit_rsrc;
    CUgraphicsResource id2_blit_rsrc;
  };
  bool rebuild_cuda_consumed_rsrcs_;

  std::map<GpuId, ConsumedResources> consumed_rsrcs_;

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
