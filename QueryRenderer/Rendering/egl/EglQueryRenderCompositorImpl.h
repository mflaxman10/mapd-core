#ifndef QUERYRENDERER_IMPL_EGL_EGLQUERYRENDERCOMPOSITORIMPL_H_
#define QUERYRENDERER_IMPL_EGL_EGLQUERYRENDERCOMPOSITORIMPL_H_

#define EGL_EGLEXT_PROTOTYPES  // for EGL extensions

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <CudaMgr/CudaMgr.h>
#include <Rendering/Renderer/GL/egl/Types.h>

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
    std::unordered_map<::Rendering::GL::GLTexture2d*, ::Rendering::GL::GLTexture2dWkPtr>;

typedef std::vector<AccumulatorMap> AccumulatorArray;

class EglQueryRenderCompositorImpl : public QueryRenderCompositorImpl {
 public:
  struct CudaStateGuard {
    ::Rendering::DeviceContextShPtr deviceContextPtr;
    CUcontext ctx;
    std::unordered_set<CUgraphicsResource> mappedCudaRsrcs;

    CudaStateGuard(EglQueryRenderCompositorImpl* currCompositor);
    CudaStateGuard(const ::Rendering::DeviceContextShPtr deviceContextPtr,
                   const CUcontext& ctx);
    ~CudaStateGuard();

    void mapCudaRsrc(CUgraphicsResource& cudaRsrc);
    void mapCudaRsrcs(std::vector<CUgraphicsResource>& cudaRsrcs);
    void unmapCudaRsrc(CUgraphicsResource& cudaRsrc);
    void unmapAllCudaRsrcs();
  };

  ~EglQueryRenderCompositorImpl();

  ::Rendering::GL::GLTexture2dShPtr createFboTexture2d(
      ::Rendering::GL::OpenGLContext* glContext,
      FboAttachment texType) final;

  void registerAccumulatorTexture(::Rendering::GL::GLTexture2dShPtr& tex,
                                  size_t accumIdx,
                                  size_t numTexturesInArray) final;

  void unregisterAccumulatorTexture(const ::Rendering::GL::GLTexture2dShPtr& tex,
                                    size_t accumIdx) final;
  void unregisterAllAccumulatorTextures() final;

  void render(QueryRenderer* queryRenderer,
              const std::set<GpuId>& usedGpus,
              PerPassGpuCBFunc perPassGpuOverrideCB,
              PassCompleteCBFunc passCompleteOverrideCB) final;

  ::Rendering::GL::GLTexture2dArrayShPtr getAccumulationTextureArrayPtr() final {
    return _accumulationTextureArray;
  }

 private:
  static const int maxAccumColors;

  EglQueryRenderCompositorImpl(QueryRenderManager* prnt,
                               ::Rendering::DeviceContextShPtr deviceContextPtr,
                               const size_t width,
                               const size_t height,
                               const size_t numSamples,
                               const bool doHitTest,
                               const bool doDepthTest,
                               const bool doStencil,
                               const bool supportsInt64);

  void _resizeImpl(size_t width, size_t height) final;
  void _initAccumResources(size_t width, size_t height, size_t depth);
  void _cleanupAccumResources();
  void _initResources(QueryRenderManager* queryRenderer, const bool supportsInt64);

  void _postPassPerGpuCB(::Rendering::DeviceContext* srcDeviceContext,
                         QueryFramebufferShPtr& framebufferPtr,
                         const size_t width,
                         const size_t height,
                         const bool doHitTest,
                         const bool doDepthTest,
                         const int passCnt,
                         ScaleShPtr& accumulatorScalePtr,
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

  // TODO(scb) ownership policy consistency
  // glxCompositor stores a weak_ptr, and we probably should here too
  // but I want to more carefully audit startup/shutdown ownership at the
  // system level before changing.
  // NOTE that CudaStateGuard also stores a shared_ptr
  ::Rendering::DeviceContextShPtr _deviceContextPtr;
  ::Rendering::GL::OpenGLContext* _glContext;
  ::Rendering::GL::GLVertexBufferShPtr _rectvbo;
  ::Rendering::GL::GLShaderShPtr _shader;
  ::Rendering::GL::GLVertexArrayShPtr _vao;

  std::vector<::Rendering::GL::GLTexture2dArrayShPtr> _rgbaTextureArrays;
  std::vector<CUgraphicsResource> _rgbaRsrcs;

  ::Rendering::GL::GLTexture2dArrayShPtr _id1ATextureArray;
  CUgraphicsResource _id1ARsrc;

  ::Rendering::GL::GLTexture2dArrayShPtr _id1BTextureArray;
  CUgraphicsResource _id1BRsrc;

  ::Rendering::GL::GLTexture2dArrayShPtr _id2TextureArray;
  CUgraphicsResource _id2Rsrc;

  ::Rendering::GL::GLShaderShPtr _accumulatorShader;
  ::Rendering::GL::GLTexture2dArrayShPtr _accumulationTextureArray;
  ::Rendering::GL::GLTexture2dArrayShPtr _accumulationCpTextureArray;
  CUgraphicsResource _accumulationCpRsrc;

  struct ConsumedRsrc {
    ::Rendering::GL::GLTexture2d* txPtr;
    ::Rendering::GL::GLTexture2dWkPtr txWkPtr;
    CUgraphicsResource txCudaRsrc;

    ConsumedRsrc() : txPtr(nullptr), txWkPtr(), txCudaRsrc(0) {}
    ConsumedRsrc(::Rendering::GL::GLTexture2dShPtr& txShPtr)
        : txPtr(txShPtr.get()), txWkPtr(txShPtr) {}

    void set(::Rendering::GL::GLTexture2dShPtr& tx) {
      txPtr = tx.get();
      txWkPtr = tx;
    }

    void empty() {
      txPtr = nullptr;
      txWkPtr.reset();
      txCudaRsrc = 0;
    }

    bool isEmpty() { return (txPtr == nullptr); }
  };

  struct UpdateCudaRsrc {
    UpdateCudaRsrc(CUgraphicsResource& rsrc) : newCudaRsrc(rsrc) {}
    UpdateCudaRsrc(CUgraphicsResource&& rsrc) : newCudaRsrc(rsrc) {}
    void operator()(ConsumedRsrc& rsrc) { rsrc.txCudaRsrc = newCudaRsrc; }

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
                                           ::Rendering::GL::GLTexture2d*,
                                           &ConsumedRsrc::txPtr>>,
          ::boost::multi_index::random_access<::boost::multi_index::tag<inorder>>>>
      ConsumedRsrcMap;

  struct ConsumedResources {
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
  std::shared_ptr<RootPerGpuDataMap> _qrmPerGpuDataPtr;

  friend class ::QueryRenderer::QueryRenderCompositor;
  friend struct ActiveRendererGuard;
};

}  // namespace EGL
}  // namespace Impl
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_IMPL_EGL_EGLQUERYRENDERCOMPOSITORIMPL_H_
