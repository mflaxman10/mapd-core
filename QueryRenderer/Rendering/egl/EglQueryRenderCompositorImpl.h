#ifndef QUERYRENDERER_IMPL_EGL_EGLQUERYRENDERCOMPOSITORIMPL_H_
#define QUERYRENDERER_IMPL_EGL_EGLQUERYRENDERCOMPOSITORIMPL_H_

#define EGL_EGLEXT_PROTOTYPES  // for EGL extensions

#include <map>
#include <memory>

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/member.hpp>
#include <boost/multi_index/random_access_index.hpp>
#include <boost/multi_index/tag.hpp>
#include <boost/multi_index_container.hpp>

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <CudaMgr/CudaMgr.h>
#include <GfxDriver/Drivers/GL/egl/Types.h>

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
    const ::GfxDriver::DeviceContext& deviceContext;
    CUcontext ctx;
    std::unordered_set<CUgraphicsResource> mappedCudaRsrcs;

    CudaStateGuard(EglQueryRenderCompositorImpl* currCompositor);
    CudaStateGuard(const ::GfxDriver::DeviceContext& deviceContext, const CUcontext& ctx);
    ~CudaStateGuard();

    void mapCudaRsrc(CUgraphicsResource& cudaRsrc);
    void mapCudaRsrcs(std::vector<CUgraphicsResource>& cudaRsrcs);
    void unmapCudaRsrc(CUgraphicsResource& cudaRsrc);
    void unmapAllCudaRsrcs();
  };

  EglQueryRenderCompositorImpl(const GlobalRenderContext& globalContext,
                               const CudaMgr_Namespace::CudaMgr* cudaMgr,
                               const ::GfxDriver::DeviceContext& deviceContext,
                               const size_t width,
                               const size_t height,
                               const size_t numSamples,
                               const bool doHitTest,
                               const bool doDepthTest,
                               const bool doStencil);
  ~EglQueryRenderCompositorImpl() override;

  ::GfxDriver::Texture2d* createFboTexture2d(const std::string& resourceTrackingString,
                                             const ::GfxDriver::DeviceContext& deviceCtx,
                                             FboAttachment texType) final;

  void registerAccumulatorTexture(::GfxDriver::Texture2d* tex,
                                  size_t accumIdx,
                                  size_t numTexturesInArray) final;

  void unregisterAccumulatorTexture(const ::GfxDriver::Texture2d* tex,
                                    size_t accumIdx) final;
  void unregisterAllAccumulatorTextures() final;

  void render(const QueryRendererContext& ctx,
              const std::set<GpuId>& usedGpus,
              PerPassGpuCBFunc perPassGpuOverrideCB,
              PassCompleteCBFunc passCompleteOverrideCB) final;

  ::GfxDriver::Texture2dArray* getAccumulationTextureArrayPtr() final {
    return _accumulationTextureArray;
  }

 private:
  static const int maxAccumColors;

  void _resizeImpl(size_t width, size_t height) final;
  void _initAccumResources(size_t width, size_t height, size_t depth);
  void _cleanupAccumResources();
  void _initResources();

  void _postPassPerGpuCB(const ::GfxDriver::DeviceContext& srcDeviceCtx,
                         QueryFramebuffer& framebuffer,
                         const size_t width,
                         const size_t height,
                         const bool doHitTest,
                         const bool doDepthTest,
                         const int passCnt,
                         ScaleAccumRender* accumRenderer,
                         const int accumulatorCnt);

  void _compositePass(const std::set<GpuId>& renderUsedGpus,
                      const std::set<GpuId>& passUsedGpus,
                      const size_t width,
                      const size_t height,
                      const bool doHitTest,
                      const bool doDepthTest,
                      const int passCnt,
                      ScaleAccumRender* accumRenderer);

  GpuId _startGpuId;
  const CudaMgr_Namespace::CudaMgr* _cudaMgr;

  const ::GfxDriver::DeviceContext& _deviceContext;

  ::GfxDriver::GL::GLShaderShPtr _shader;

  std::vector<::GfxDriver::Texture2dArray*> _rgbaTextureArrays;
  std::vector<CUgraphicsResource> _rgbaRsrcs;

  ::GfxDriver::Texture2dArray* _id1ATextureArray;
  CUgraphicsResource _id1ARsrc;

  ::GfxDriver::Texture2dArray* _id1BTextureArray;
  CUgraphicsResource _id1BRsrc;

  ::GfxDriver::Texture2dArray* _id2TextureArray;
  CUgraphicsResource _id2Rsrc;

  ::GfxDriver::GL::GLShaderShPtr _accumulatorShader;
  ::GfxDriver::Texture2dArray* _accumulationTextureArray;
  ::GfxDriver::Texture2dArray* _accumulationCpTextureArray;
  CUgraphicsResource _accumulationCpRsrc;

  struct ConsumedRsrc {
    ::GfxDriver::Texture2d* txPtr;
    CUgraphicsResource txCudaRsrc;

    ConsumedRsrc() : txPtr(nullptr), txCudaRsrc(0) {}
    ConsumedRsrc(::GfxDriver::Texture2d* txShPtr) : txPtr(txShPtr) {}

    void set(::GfxDriver::Texture2d* tx) { txPtr = tx; }

    void empty() {
      txPtr = nullptr;
      CHECK(txCudaRsrc == 0)
          << "Texture rsrc emptied but hasn't had it's cuda resource cleared.";
      txCudaRsrc = 0;
    }

    bool isEmpty() { return (txPtr == nullptr); }
  };

  struct UpdateCudaRsrc {
    UpdateCudaRsrc(CUgraphicsResource& rsrc) : newCudaRsrc(rsrc) {}
    UpdateCudaRsrc(CUgraphicsResource&& rsrc) : newCudaRsrc(rsrc) {}
    void operator()(ConsumedRsrc& rsrc) {
      CHECK(!rsrc.txCudaRsrc);
      rsrc.txCudaRsrc = newCudaRsrc;
    }

   private:
    CUgraphicsResource newCudaRsrc;
  };

  struct inorder {};
  typedef ::boost::multi_index_container<
      ConsumedRsrc,
      ::boost::multi_index::indexed_by<
          // hashed on resource pointer
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::
                  member<ConsumedRsrc, ::GfxDriver::Texture2d*, &ConsumedRsrc::txPtr>>,
          ::boost::multi_index::random_access<::boost::multi_index::tag<inorder>>>>
      ConsumedRsrcMap;

  struct ConsumedResources {
    ConsumedResources() : id1ABlitRsrc(0), id1BBlitRsrc(0), id2BlitRsrc(0) {}
    ConsumedRsrcMap rgbaTextures;
    ConsumedRsrcMap id1ATextures;
    ConsumedRsrcMap id1BTextures;
    ConsumedRsrcMap id2Textures;
    // TODO(croot): support depth

    std::vector<ConsumedRsrc> accumTextures;

    std::vector<CUgraphicsResource> rgbaSamplesRsrcs;
    CUgraphicsResource id1ABlitRsrc;
    CUgraphicsResource id1BBlitRsrc;
    CUgraphicsResource id2BlitRsrc;
  };
  bool _rebuildCudaConsumedRsrcs;

  std::map<GpuId, ConsumedResources> _consumedRsrcs;

  CudaStateGuard* _rndrCudaStateGuard;

  PerPassGpuCBFunc _perPassGpuOverrideCB;
  PassCompleteCBFunc _passCompleteOverrideCB;
  const RootPerGpuDataMap* _qrmPerGpuDataPtr;

  friend class ::QueryRenderer::QueryRenderCompositor;
  friend struct ActiveRendererGuard;
};

}  // namespace EGL
}  // namespace Impl
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_IMPL_EGL_EGLQUERYRENDERCOMPOSITORIMPL_H_
