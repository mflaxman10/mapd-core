#ifndef QUERYRENDERER_IMPL_EGL_EGLQUERYRENDERCOMPOSITORIMPL_H_
#define QUERYRENDERER_IMPL_EGL_EGLQUERYRENDERCOMPOSITORIMPL_H_

#define EGL_EGLEXT_PROTOTYPES  // for EGL extensions

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <CudaMgr/CudaMgr.h>
#include <GfxDriver/Drivers/GL/egl/Types.h>

#include "../../PerGpuData.h"
#include "../../Scales/Types.h"
#include "../QueryRenderCompositor.h"

#include <map>
#include <memory>

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/member.hpp>
#include <boost/multi_index/random_access_index.hpp>
#include <boost/multi_index/tag.hpp>
#include <boost/multi_index_container.hpp>

#ifndef HAVE_CUDA
typedef int CUgraphicsResource;
#endif  // HAVE_CUDA

namespace QueryRenderer {
namespace Impl {
namespace EGL {

using AccumulatorMap =
    std::unordered_map<::GfxDriver::GL::GLTexture2d*, ::GfxDriver::GL::GLTexture2dWkPtr>;

using AccumulatorArray = std::vector<AccumulatorMap>;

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

  EglQueryRenderCompositorImpl(QueryRenderManager* prnt,
                               const ::GfxDriver::DeviceContext& deviceContext,
                               const size_t width,
                               const size_t height,
                               const size_t numSamples,
                               const bool doHitTest,
                               const bool doDepthTest,
                               const bool doStencil);
  ~EglQueryRenderCompositorImpl() override;

  ::GfxDriver::GL::GLTexture2dShPtr createFboTexture2d(
      const ::GfxDriver::DeviceContext& deviceCtx,
      FboAttachment texType) final;

  void registerAccumulatorTexture(::GfxDriver::GL::GLTexture2dShPtr& tex,
                                  size_t accumIdx,
                                  size_t numTexturesInArray) final;

  void unregisterAccumulatorTexture(const ::GfxDriver::GL::GLTexture2dShPtr& tex,
                                    size_t accumIdx) final;
  void unregisterAllAccumulatorTextures() final;

  void render(QueryRenderer* queryRenderer,
              const std::set<GpuId>& usedGpus,
              PerPassGpuCBFunc perPassGpuOverrideCB,
              PassCompleteCBFunc passCompleteOverrideCB) final;

  ::GfxDriver::GL::GLTexture2dArrayShPtr getAccumulationTextureArrayPtr() final {
    return _accumulationTextureArray;
  }

 private:
  static const int maxAccumColors;

  void _resizeImpl(size_t width, size_t height) final;
  void _initAccumResources(size_t width, size_t height, size_t depth);
  void _cleanupAccumResources();
  void _initResources(QueryRenderManager* queryRenderer);

  void _postPassPerGpuCB(const ::GfxDriver::DeviceContext& srcDeviceCtx,
                         QueryFramebuffer& framebuffer,
                         const size_t width,
                         const size_t height,
                         const bool doHitTest,
                         const bool doDepthTest,
                         const int passCnt,
                         ScaleAccumRender* accumRender,
                         const int accumulatorCnt);

  void _compositePass(const std::set<GpuId>& renderUsedGpus,
                      const std::set<GpuId>& passUsedGpus,
                      const size_t width,
                      const size_t height,
                      const bool doHitTest,
                      const bool doDepthTest,
                      const int passCnt,
                      ScaleShPtr& accumulatorScalePtr);

  GpuId _startGpuId;
  const CudaMgr_Namespace::CudaMgr* _cudaMgr;

  const ::GfxDriver::DeviceContext& _deviceContext;

  ::GfxDriver::GL::GLShaderShPtr _shader;

  std::vector<::GfxDriver::GL::GLTexture2dArrayShPtr> _rgbaTextureArrays;
  std::vector<CUgraphicsResource> _rgbaRsrcs;

  ::GfxDriver::GL::GLTexture2dArrayShPtr _id1ATextureArray;
  CUgraphicsResource _id1ARsrc;

  ::GfxDriver::GL::GLTexture2dArrayShPtr _id1BTextureArray;
  CUgraphicsResource _id1BRsrc;

  ::GfxDriver::GL::GLTexture2dArrayShPtr _id2TextureArray;
  CUgraphicsResource _id2Rsrc;

  ::GfxDriver::GL::GLShaderShPtr _accumulatorShader;
  ::GfxDriver::GL::GLTexture2dArrayShPtr _accumulationTextureArray;
  ::GfxDriver::GL::GLTexture2dArrayShPtr _accumulationCpTextureArray;
  CUgraphicsResource _accumulationCpRsrc;

  struct ConsumedRsrc {
    ::GfxDriver::GL::GLTexture2d* txPtr;
    ::GfxDriver::GL::GLTexture2dWkPtr txWkPtr;
    CUgraphicsResource txCudaRsrc;

    ConsumedRsrc() : txPtr(nullptr), txWkPtr(), txCudaRsrc(0) {}
    ConsumedRsrc(::GfxDriver::GL::GLTexture2dShPtr& txShPtr)
        : txPtr(txShPtr.get()), txWkPtr(txShPtr) {}

    void set(::GfxDriver::GL::GLTexture2dShPtr& tx) {
      txPtr = tx.get();
      txWkPtr = tx;
    }

    void empty() {
      txPtr = nullptr;
      txWkPtr.reset();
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
              ::boost::multi_index::member<ConsumedRsrc,
                                           ::GfxDriver::GL::GLTexture2d*,
                                           &ConsumedRsrc::txPtr>>,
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
