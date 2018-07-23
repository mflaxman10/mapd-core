#include "../../Scales/Scale.h"

#include <Rendering/RenderError.h>
#include <Rendering/Renderer/GL/GLResourceManager.h>
#include <Rendering/Renderer/GL/egl/EglDisplayManager.h>
#include <Rendering/Renderer/GL/egl/EglGLRenderer.h>
#include <Rendering/ShaderCompiler/Library.h>
#include <Shared/scope.h>
#include "../../QueryRenderManager.h"
#include "../../QueryRenderer.h"
#include "../../QueryRendererContext.h"
#include "../QueryFramebuffer.h"
#include "../QueryRenderSMAAPass.h"
#include "EglQueryRenderCompositorImpl.h"

using namespace gl;  // note, we need to do this before importing from cudaGL.h

#ifdef HAVE_CUDA
#include <cudaGL.h>
#include "../../Utils/CudaUtils.h"
#endif  // HAVE_CUDA

namespace QueryRenderer {
namespace Impl {
namespace EGL {

using ::Rendering::GL::EGL::EglDisplayShPtr;
using ::Rendering::GL::EGL::EglGLRenderer;

using ::Rendering::GL::GLRenderer;
using ::Rendering::GL::GLRendererShPtr;
using ::Rendering::GL::GLResourceManagerShPtr;
using ::Rendering::GL::Resources::GLInterleavedBufferLayout;
using ::Rendering::GL::Resources::GLInterleavedBufferLayoutShPtr;
using ::Rendering::GL::Resources::GLRenderbufferShPtr;
using ::Rendering::GL::Resources::GLShaderShPtr;
using ::Rendering::GL::Resources::GLTexture2dArrayShPtr;
using ::Rendering::GL::Resources::GLTexture2dShPtr;
using ::Rendering::GL::Resources::GLVertexArrayShPtr;
using ::Rendering::GL::Resources::GLVertexBufferShPtr;

using ::Rendering::GL::Resources::GLTexture2dSampleProps;

#ifdef HAVE_CUDA
namespace {
static const std::string errAppendStr = "EGL compositing";

void copyTextureToTextureArray(
    EglQueryRenderCompositorImpl::CudaStateGuard& cudaStateGuard,
    const CUcontext& srcCtx,
    const GpuId srcGpuId,
    CUgraphicsResource& srcTexRsrc,
    const CUcontext& dstCtx,
    const GpuId dstGpuId,
    CUgraphicsResource& dstTexArrayRsrc,
    const size_t dstTexArrayIdx,
    const size_t width,
    const size_t height,
    const size_t numElemBytes,
    const bool doAsync = true) {
  CUarray dstTexPtr;
  CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
      cuGraphicsSubResourceGetMappedArray(&dstTexPtr, dstTexArrayRsrc, dstTexArrayIdx, 0),
      dstGpuId,
      errAppendStr);

  CUarray srcTexPtr;
  cudaStateGuard.mapCudaRsrc(srcTexRsrc);
  CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
      cuGraphicsSubResourceGetMappedArray(&srcTexPtr, srcTexRsrc, 0, 0),
      srcGpuId,
      errAppendStr);

  // TODO(croot):
  // Using cuArrayGetDescriptor(), should I verify that the width/height
  // and element/pixel type are correct?

  CUDA_MEMCPY3D_PEER copyParams;
  copyParams.Depth = 1;
  copyParams.Height = height;
  copyParams.WidthInBytes = width * numElemBytes;
  copyParams.dstArray = dstTexPtr;
  copyParams.dstContext = dstCtx;
  copyParams.dstDevice = 0;
  copyParams.dstHeight = height;
  copyParams.dstHost = 0;
  copyParams.dstLOD = 0;
  copyParams.dstMemoryType = CU_MEMORYTYPE_ARRAY;
  copyParams.dstPitch = 0;
  copyParams.dstXInBytes = 0;
  copyParams.dstY = 0;
  copyParams.dstZ = 0;
  copyParams.srcArray = srcTexPtr;
  copyParams.srcContext = srcCtx;
  copyParams.srcDevice = 0;
  copyParams.srcHeight = height;
  copyParams.srcHost = 0;
  copyParams.srcLOD = 0;
  copyParams.srcMemoryType = CU_MEMORYTYPE_ARRAY;
  copyParams.srcPitch = 0;
  copyParams.srcXInBytes = 0;
  copyParams.srcY = 0;
  copyParams.srcZ = 0;

  if (doAsync) {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuMemcpy3DPeerAsync(&copyParams, 0), srcGpuId, errAppendStr);
  } else {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuMemcpy3DPeer(&copyParams), srcGpuId, errAppendStr);
  }
}

CUgraphicsResource initCudaGraphicsResource(
    const GpuId gpuId,
    const GLuint glTexId,
    const GLenum glTarget,
    unsigned int usageFlags = CU_GRAPHICS_REGISTER_FLAGS_NONE) {
  CUdevice ctxDevice;

  CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&ctxDevice), gpuId);

  RUNTIME_EX_ASSERT(ctxDevice == static_cast<int>(gpuId),
                    "Invalid cuda context when registering a texture for egl "
                    "compositing. GL resource gpu id: " +
                        std::to_string(gpuId) + " does not match cuda device id: " +
                        std::to_string(ctxDevice) + ".");

  CUgraphicsResource rsrc;
  auto result = cuGraphicsGLRegisterImage(&rsrc, glTexId, glTarget, usageFlags);

  if (result == CUDA_ERROR_UNKNOWN || result == CUDA_ERROR_NOT_SUPPORTED) {
    throw ::Rendering::OutOfGpuMemoryError(
        "Cuda error code=" + std::to_string(result) +
        ", CUDA_ERROR_UNKNOWN/CUDA_ERROR_NOT_SUPPORTED, possibly not enough gpu memory "
        "available on gpu " +
        std::to_string(gpuId) + " for the requested texture id " +
        std::to_string(glTexId) + ".");
  }

  CHECK_RENDER_CUDA_ERRORS_MEMCHECK(result, gpuId, errAppendStr);

  return rsrc;
}

void destroyCudaGraphicsResource(const GpuId gpuId, CUgraphicsResource& cudaRsrc) {
  CUdevice ctxDevice;

  auto result = cuCtxGetDevice(&ctxDevice);
  if (result != CUDA_ERROR_DEINITIALIZED) {
    CHECK_RENDER_CUDA_ERRORS(result, gpuId);

    RUNTIME_EX_ASSERT(ctxDevice == static_cast<int>(gpuId),
                      "Invalid cuda context when unregistering a texture used for egl "
                      "compositing. GL resource gpu id: " +
                          std::to_string(gpuId) + " does not match cuda device id: " +
                          std::to_string(ctxDevice) + ".");

    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsUnregisterResource(cudaRsrc), gpuId, errAppendStr);
  }
}
}  // namespace
#endif

EglQueryRenderCompositorImpl::CudaStateGuard::CudaStateGuard(
    EglQueryRenderCompositorImpl* currCompositor)
    : renderer(currCompositor->_rendererPtr) {
  CHECK(renderer);
#ifdef HAVE_CUDA
  const auto gpuId = renderer->getGpuId();
  auto gpuIdx = gpuId - currCompositor->_startGpuId;
  auto& cudaCtxVector = currCompositor->_cudaMgr->getDeviceContexts();
  ctx = cudaCtxVector[gpuIdx];
  CHECK_RENDER_CUDA_ERRORS(cuCtxPushCurrent(ctx), gpuId);
#endif
}

EglQueryRenderCompositorImpl::CudaStateGuard::CudaStateGuard(
    const GLRendererShPtr& rendererPtr,
    const CUcontext& ctx)
    : renderer(rendererPtr), ctx(ctx) {
  CHECK(renderer);
#ifdef HAVE_CUDA
  CHECK_RENDER_CUDA_ERRORS(cuCtxPushCurrent(ctx), renderer->getGpuId());
#endif
}

EglQueryRenderCompositorImpl::CudaStateGuard::~CudaStateGuard() {
#ifdef HAVE_CUDA
  if (mappedCudaRsrcs.size()) {
    auto currRenderer = GLRenderer::getCurrentThreadRenderer();
    ScopeGuard rendererReset = [this, currRenderer] {
      if (currRenderer != renderer.get()) {
        if (currRenderer) {
          currRenderer->makeActiveOnCurrentThread();
        } else {
          renderer->makeInactive();
        }
      }
    };
    renderer->makeActiveOnCurrentThread();
    unmapAllCudaRsrcs();
  }
  CHECK_RENDER_CUDA_ERRORS(cuCtxPopCurrent(0), renderer->getGpuId());
#endif
}

void EglQueryRenderCompositorImpl::CudaStateGuard::mapCudaRsrc(
    CUgraphicsResource& cudaRsrc) {
#ifdef HAVE_CUDA
  if (mappedCudaRsrcs.find(cudaRsrc) == mappedCudaRsrcs.end()) {
    std::unique_ptr<CudaStateGuard>
        newGuard;  // used if we need to reset the cuda context
    CUdevice currDev;
    const auto gpuId = renderer->getGpuId();
    CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&currDev), gpuId);
    if (currDev != static_cast<int>(gpuId)) {
      newGuard.reset(new CudaStateGuard(renderer, ctx));
    }

    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsMapResources(1, &cudaRsrc, 0), gpuId, errAppendStr);
    mappedCudaRsrcs.insert(cudaRsrc);
  }
#endif
}

void EglQueryRenderCompositorImpl::CudaStateGuard::mapCudaRsrcs(
    std::vector<CUgraphicsResource>& cudaRsrcs) {
#ifdef HAVE_CUDA
  if (cudaRsrcs.size()) {
    std::unique_ptr<CudaStateGuard>
        newGuard;  // used if we need to reset the cuda context
    CUdevice currDev;
    const auto gpuId = renderer->getGpuId();
    CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&currDev), gpuId);
    if (currDev != static_cast<int>(gpuId)) {
      newGuard.reset(new CudaStateGuard(renderer, ctx));
    }

    for (auto& cudaRsrc : cudaRsrcs) {
      if (mappedCudaRsrcs.find(cudaRsrc) == mappedCudaRsrcs.end()) {
        CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
            cuGraphicsMapResources(1, &cudaRsrc, 0), gpuId, errAppendStr);
        mappedCudaRsrcs.insert(cudaRsrc);
      }
    }
  }
#endif
}

void EglQueryRenderCompositorImpl::CudaStateGuard::unmapCudaRsrc(
    CUgraphicsResource& cudaRsrc) {
#ifdef HAVE_CUDA
  auto itr = mappedCudaRsrcs.find(cudaRsrc);
  if (itr != mappedCudaRsrcs.end()) {
    std::unique_ptr<CudaStateGuard>
        newGuard;  // used if we need to reset the cuda context
    CUdevice currDev;
    const auto gpuId = renderer->getGpuId();
    CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&currDev), gpuId);
    if (currDev != static_cast<int>(gpuId)) {
      newGuard.reset(new CudaStateGuard(renderer, ctx));
    }

    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsUnmapResources(1, &cudaRsrc, 0), gpuId, errAppendStr);
    mappedCudaRsrcs.erase(itr);
  }
#endif
}

void EglQueryRenderCompositorImpl::CudaStateGuard::unmapAllCudaRsrcs() {
#ifdef HAVE_CUDA
  const auto gpuId = renderer->getGpuId();
  for (auto rsrc : mappedCudaRsrcs) {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsUnmapResources(1, &rsrc, 0), gpuId, errAppendStr);
  }
  mappedCudaRsrcs.clear();
#endif
}

const int EglQueryRenderCompositorImpl::maxAccumColors = static_cast<int>(
    BaseScale::convertNumAccumTexturesToNumAccumVals(BaseScale::maxAccumTextures,
                                                     AccumulatorType::BLEND));

EglQueryRenderCompositorImpl::EglQueryRenderCompositorImpl(
    QueryRenderManager* prnt,
    ::Rendering::RendererShPtr& rendererPtr,
    const size_t width,
    const size_t height,
    const size_t numSamples,
    const bool doHitTest,
    const bool doDepthTest,
    const bool doStencil,
    const bool supportsInt64)
    : QueryRenderCompositorImpl(prnt,
                                rendererPtr,
                                width,
                                height,
                                numSamples,
                                doHitTest,
                                doDepthTest,
                                doStencil)
    , _startGpuId(prnt->getStartGpuId())
    , _rebuildCudaConsumedRsrcs(false) {
#ifdef HAVE_CUDA
  _cudaMgr = prnt->getCudaMgr();
  _rendererPtr = std::dynamic_pointer_cast<GLRenderer>(rendererPtr);
  CHECK(_rendererPtr);

  _initResources(prnt, supportsInt64);
#endif
}

void EglQueryRenderCompositorImpl::_initResources(QueryRenderManager* queryRenderManager,
                                                  const bool supportsInt64) {
#ifdef HAVE_CUDA
  auto gpuId = _rendererPtr->getGpuId();
  _rendererPtr->makeActiveOnCurrentThread();
  GLResourceManagerShPtr rsrcMgr = _rendererPtr->getResourceManager();
  ::Rendering::ShaderCompiler::LibraryShPtr shaderLib = _rendererPtr->getShaderLibrary();

  // create a rectangle vertex buffer that will cover the entire buffer
  // and textured with the textures from all the gpus
  GLInterleavedBufferLayoutShPtr bufferLayout(
      new GLInterleavedBufferLayout(_rendererPtr->getSupportedExtensions()));
  bufferLayout->addAttribute<float, 2>("pos");
  _rectvbo = rsrcMgr->createVertexBuffer<float>(
      {-1.0, -1.0, 1.0, -1.0, -1.0, 1.0, 1.0, 1.0}, bufferLayout);

  std::string fragSrc;

  const auto numSamples = getNumSamples();
  bool doMultiSample = (numSamples > 1);

  if (doMultiSample) {
    fragSrc = shaderLib->get("Rendering/egl/eglMultiGpuComposite.frag");
    boost::replace_first(fragSrc, "<numSamples>", std::to_string(numSamples));
  } else {
    fragSrc = shaderLib->get("Rendering/multiGpuComposite.frag");
  }
  boost::replace_first(fragSrc, "<doMultiSample>", std::to_string(doMultiSample));
  boost::replace_first(fragSrc, "<maxAccumColors>", std::to_string(maxAccumColors));

  _shader =
      rsrcMgr->createShader(shaderLib->get("Rendering/multiGpuComposite.vert"), fragSrc);
  _rendererPtr->bindShader(_shader);

  // TODO(croot): automate the texture image unit binding
  auto lastUsedImgUnit = _shader->setSamplerArrayTextureImageUnit(
      "rgbaArraySampler", GL_TEXTURE0, numSamples);
  _shader->setSamplerTextureImageUnit("id1AArraySampler", lastUsedImgUnit + 1);
  _shader->setSamplerTextureImageUnit("id1BArraySampler", lastUsedImgUnit + 2);
  _shader->setSamplerTextureImageUnit("id2ArraySampler", lastUsedImgUnit + 3);

  _vao = rsrcMgr->createVertexArray({{_rectvbo, {}}});

  size_t width = getWidth();
  size_t height = getHeight();
  size_t depth = queryRenderManager->getPerGpuData()->size();
  if (depth == 0) {
    // the texture array needs to be initialized to something
    depth = 1;
  }
  GLTexture2dSampleProps sampleProps;

  _rgbaTextureArrays.resize(numSamples);
  _rgbaRsrcs.resize(numSamples);

  for (size_t i = 0; i < numSamples; ++i) {
    _rgbaTextureArrays[i] =
        rsrcMgr->createTexture2dArray(width, height, depth, GL_RGBA8, 1, sampleProps);
    _rgbaRsrcs[i] = initCudaGraphicsResource(gpuId,
                                             _rgbaTextureArrays[i]->getId(),
                                             _rgbaTextureArrays[i]->getTarget(),
                                             CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
  }

  if (doHitTest()) {
    _id1ATextureArray =
        rsrcMgr->createTexture2dArray(width, height, depth, GL_R32UI, 1, sampleProps);
    _id1ARsrc = initCudaGraphicsResource(gpuId,
                                         _id1ATextureArray->getId(),
                                         _id1ATextureArray->getTarget(),
                                         CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);

    if (supportsInt64) {
      _id1BTextureArray =
          rsrcMgr->createTexture2dArray(width, height, depth, GL_R32UI, 1, sampleProps);
      _id1BRsrc = initCudaGraphicsResource(gpuId,
                                           _id1BTextureArray->getId(),
                                           _id1BTextureArray->getTarget(),
                                           CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
    }

    _id2TextureArray =
        rsrcMgr->createTexture2dArray(width, height, depth, GL_R32I, 1, sampleProps);
    _id2Rsrc = initCudaGraphicsResource(gpuId,
                                        _id2TextureArray->getId(),
                                        _id2TextureArray->getTarget(),
                                        CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
  }
#endif
}

EglQueryRenderCompositorImpl::~EglQueryRenderCompositorImpl() {
  // need to make the renderer active to properly delete the GL resources
  // TODO(croot): reset to previously active renderer?

#ifdef HAVE_CUDA
  const auto doMultiSample = (getNumSamples() > 1);
  auto qrmPerGpuDataPtr = _renderManager->getPerGpuData();
  auto& cudaCtxVector = _cudaMgr->getDeviceContexts();
  for (auto& itr : _consumedRsrcs) {
    auto perGpuItem = qrmPerGpuDataPtr->find(itr.first);
    if (perGpuItem == qrmPerGpuDataPtr->end()) {
      std::cerr << itr.first << " " << qrmPerGpuDataPtr->size();
      for (const auto& myitr : *qrmPerGpuDataPtr) {
        std::cerr << " " << myitr->gpuId;
      }
      CHECK(false);
    }
    CHECK(perGpuItem != qrmPerGpuDataPtr->end())
        << itr.first << " " << qrmPerGpuDataPtr->size() << " "
        << (*qrmPerGpuDataPtr->begin())->gpuId;
    (*perGpuItem)->makeActiveOnCurrentThread();

    auto gpuIdx = itr.first - _startGpuId;
    CudaStateGuard cudaStateGuard((*perGpuItem)->getGLRendererShPtr(),
                                  cudaCtxVector[gpuIdx]);

    if (doMultiSample) {
      for (auto& rsrc : itr.second.rgbaSamplesRsrcs) {
        destroyCudaGraphicsResource(itr.first, rsrc);
      }
      if (itr.second.id1ABlitRsrc) {
        destroyCudaGraphicsResource(itr.first, itr.second.id1ABlitRsrc);
      }
      if (itr.second.id1BBlitRsrc) {
        destroyCudaGraphicsResource(itr.first, itr.second.id1BBlitRsrc);
      }
      if (itr.second.id2BlitRsrc) {
        destroyCudaGraphicsResource(itr.first, itr.second.id2BlitRsrc);
      }
    } else {
      CUgraphicsResource tmp;
      for (auto& rsrc : itr.second.rgbaTextures) {
        tmp = rsrc.txCudaRsrc;
        destroyCudaGraphicsResource(itr.first, tmp);
      }

      for (auto& rsrc : itr.second.id1ATextures) {
        tmp = rsrc.txCudaRsrc;
        destroyCudaGraphicsResource(itr.first, tmp);
      }

      for (auto& rsrc : itr.second.id1BTextures) {
        tmp = rsrc.txCudaRsrc;
        destroyCudaGraphicsResource(itr.first, tmp);
      }

      for (auto& rsrc : itr.second.id2Textures) {
        tmp = rsrc.txCudaRsrc;
        destroyCudaGraphicsResource(itr.first, tmp);
      }

      // TODO(croot): handle depth
    }
  }

  _rendererPtr->makeActiveOnCurrentThread();
  auto gpuId = _rendererPtr->getGpuId();
  CudaStateGuard cudaStateGuard(this);
  if (_rgbaTextureArrays.size()) {
    CHECK_EQ(_rgbaTextureArrays.size(), _rgbaRsrcs.size());
    for (size_t i = 0; i < _rgbaTextureArrays.size(); ++i) {
      destroyCudaGraphicsResource(gpuId, _rgbaRsrcs[i]);
    }
  }

  if (_id1ATextureArray) {
    destroyCudaGraphicsResource(gpuId, _id1ARsrc);
  }

  if (_id1BTextureArray) {
    destroyCudaGraphicsResource(gpuId, _id1BRsrc);
  }

  if (_id2TextureArray) {
    destroyCudaGraphicsResource(gpuId, _id2Rsrc);
  }

  // TODO(croot): do depth

  if (_accumulationCpTextureArray) {
    destroyCudaGraphicsResource(gpuId, _accumulationCpRsrc);
  }
#else
  _rendererPtr->makeActiveOnCurrentThread();
#endif
}

void EglQueryRenderCompositorImpl::_resizeImpl(size_t width, size_t height) {
#ifdef HAVE_CUDA
  auto gpuId = _rendererPtr->getGpuId();

  auto prevRenderer = ::Rendering::GL::GLRenderer::getCurrentThreadRenderer();
  _rendererPtr->makeActiveOnCurrentThread();

  CudaStateGuard cudaStateGuard(this);
  if (_rgbaTextureArrays.size()) {
    CHECK_EQ(_rgbaTextureArrays.size(), _rgbaRsrcs.size());
    for (size_t i = 0; i < _rgbaTextureArrays.size(); ++i) {
      destroyCudaGraphicsResource(gpuId, _rgbaRsrcs[i]);
      _rgbaTextureArrays[i]->resize(width, height);
      _rgbaRsrcs[i] = initCudaGraphicsResource(gpuId,
                                               _rgbaTextureArrays[i]->getId(),
                                               _rgbaTextureArrays[i]->getTarget(),
                                               CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
    }
  }

  if (_id1ATextureArray) {
    CHECK(doHitTest());
    destroyCudaGraphicsResource(gpuId, _id1ARsrc);
    _id1ATextureArray->resize(width, height);
    _id1ARsrc = initCudaGraphicsResource(gpuId,
                                         _id1ATextureArray->getId(),
                                         _id1ATextureArray->getTarget(),
                                         CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
  }

  if (_id1BTextureArray) {
    CHECK(doHitTest());
    destroyCudaGraphicsResource(gpuId, _id1BRsrc);
    _id1BTextureArray->resize(width, height);
    _id1BRsrc = initCudaGraphicsResource(gpuId,
                                         _id1BTextureArray->getId(),
                                         _id1BTextureArray->getTarget(),
                                         CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
  }

  if (_id2TextureArray) {
    CHECK(doHitTest());
    destroyCudaGraphicsResource(gpuId, _id2Rsrc);
    _id2TextureArray->resize(width, height);
    _id2Rsrc = initCudaGraphicsResource(gpuId,
                                        _id2TextureArray->getId(),
                                        _id2TextureArray->getTarget(),
                                        CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
  }

  // TODO(croot): do depth

  if (_accumulationCpTextureArray) {
    destroyCudaGraphicsResource(gpuId, _accumulationCpRsrc);
    _accumulationCpTextureArray->resize(width, height);
    _accumulationCpRsrc =
        initCudaGraphicsResource(gpuId,
                                 _accumulationCpTextureArray->getId(),
                                 _accumulationCpTextureArray->getTarget(),
                                 CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
  }

  if (_accumulationTextureArray) {
    _accumulationTextureArray->resize(width, height);
  }

  if (_clearPboPtr) {
    ::Rendering::Objects::Array2d<unsigned int> clearData(width, height, 0);
    _clearPboPtr->resize(width, height, clearData.getDataPtr());
  }

  if (!_rebuildCudaConsumedRsrcs) {
    const auto doMultiSample = (getNumSamples() > 1);
    auto qrmPerGpuDataPtr = _renderManager->getPerGpuData();
    auto& cudaCtxVector = _cudaMgr->getDeviceContexts();
    for (auto& itr : _consumedRsrcs) {
      auto perGpuItem = qrmPerGpuDataPtr->find(itr.first);
      CHECK(perGpuItem != qrmPerGpuDataPtr->end());
      (*perGpuItem)->makeActiveOnCurrentThread();

      auto gpuIdx = itr.first - _startGpuId;
      CudaStateGuard cudaStateGuard((*perGpuItem)->getGLRendererShPtr(),
                                    cudaCtxVector[gpuIdx]);

      if (doMultiSample) {
        for (auto& rsrc : itr.second.rgbaSamplesRsrcs) {
          destroyCudaGraphicsResource(itr.first, rsrc);
        }
        if (itr.second.id1ABlitRsrc) {
          destroyCudaGraphicsResource(itr.first, itr.second.id1ABlitRsrc);
        }
        if (itr.second.id1BBlitRsrc) {
          destroyCudaGraphicsResource(itr.first, itr.second.id1BBlitRsrc);
        }
        if (itr.second.id2BlitRsrc) {
          destroyCudaGraphicsResource(itr.first, itr.second.id2BlitRsrc);
        }
      } else {
        CUgraphicsResource tmp;
        for (auto& rsrc : itr.second.rgbaTextures) {
          tmp = rsrc.txCudaRsrc;
          destroyCudaGraphicsResource(itr.first, tmp);
        }

        for (auto& rsrc : itr.second.id1ATextures) {
          tmp = rsrc.txCudaRsrc;
          destroyCudaGraphicsResource(itr.first, tmp);
        }

        for (auto& rsrc : itr.second.id1BTextures) {
          tmp = rsrc.txCudaRsrc;
          destroyCudaGraphicsResource(itr.first, tmp);
        }

        for (auto& rsrc : itr.second.id2Textures) {
          tmp = rsrc.txCudaRsrc;
          destroyCudaGraphicsResource(itr.first, tmp);
        }

        // TODO(croot): handle depth
      }
    }
    _rebuildCudaConsumedRsrcs = true;
  }

  if (prevRenderer) {
    prevRenderer->makeActiveOnCurrentThread();
  } else {
    auto currRenderer = ::Rendering::GL::GLRenderer::getCurrentThreadRenderer();
    currRenderer->makeInactive();
  }
#endif
}

GLTexture2dShPtr EglQueryRenderCompositorImpl::createFboTexture2d(
    ::Rendering::GL::GLRenderer* renderer,
    FboColorBuffer texType) {
  size_t width = getWidth();
  size_t height = getHeight();
  size_t numSamples = getNumSamples();

  auto gpuId = renderer->getGpuId();
  GLResourceManagerShPtr rsrcMgr = renderer->getResourceManager();
  GLTexture2dShPtr tex =
      QueryFramebuffer::createFboTexture2d(rsrcMgr, texType, width, height, numSamples);

  auto itr = _consumedRsrcs.find(gpuId);
  if (itr == _consumedRsrcs.end()) {
    auto rtn = _consumedRsrcs.emplace(
        std::piecewise_construct, std::forward_as_tuple(gpuId), std::forward_as_tuple());
    CHECK(rtn.second);
    itr = rtn.first;
  }

  switch (texType) {
    case FboColorBuffer::COLOR_BUFFER:
      itr->second.rgbaTextures.emplace(tex);
      break;
    case FboColorBuffer::ID1A_BUFFER:
      itr->second.id1ATextures.emplace(tex);
      break;
    case FboColorBuffer::ID1B_BUFFER:
      itr->second.id1BTextures.emplace(tex);
      break;
    case FboColorBuffer::ID2_BUFFER:
      itr->second.id2Textures.emplace(tex);
      break;
    default:
      CHECK(false);
  }

  _rebuildCudaConsumedRsrcs = true;

  return tex;
}

GLRenderbufferShPtr EglQueryRenderCompositorImpl::createFboRenderbuffer(
    ::Rendering::GL::GLRenderer* renderer,
    FboRenderBuffer rboType) {
  THROW_RUNTIME_EX("Depth buffers are not supported yet");
  return nullptr;
}

void EglQueryRenderCompositorImpl::_initAccumResources(size_t width,
                                                       size_t height,
                                                       size_t depth) {
#ifdef HAVE_CUDA
  GLResourceManagerShPtr rsrcMgr = nullptr;
  GLRenderer* currRenderer = nullptr;
  bool resetRenderer = false;

  auto gpuId = _rendererPtr->getGpuId();
  auto gpuIdx = gpuId - _startGpuId;
  auto& cudaCtxVector = _cudaMgr->getDeviceContexts();

  if (!_accumulationCpTextureArray) {
    currRenderer = GLRenderer::getCurrentThreadRenderer();
    if ((resetRenderer = (currRenderer != _rendererPtr.get()))) {
      _rendererPtr->makeActiveOnCurrentThread();
    }
    CudaStateGuard cudaStateGuard(_rendererPtr, cudaCtxVector[gpuIdx]);

    CHECK(!_accumulationTextureArray && !_accumulatorShader && !_clearPboPtr);

    rsrcMgr = _rendererPtr->getResourceManager();
    auto shaderLib = _rendererPtr->getShaderLibrary();

    _accumulationCpTextureArray =
        rsrcMgr->createTexture2dArray(width, height, depth, GL_R32UI);
    _accumulationCpRsrc =
        initCudaGraphicsResource(gpuId,
                                 _accumulationCpTextureArray->getId(),
                                 _accumulationCpTextureArray->getTarget(),
                                 CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
    _accumulationTextureArray =
        rsrcMgr->createTexture2dArray(width, height, depth, GL_R32UI);
    _accumulatorShader = rsrcMgr->createShader(
        shaderLib->get("Rendering/multiGpuComposite.vert"),
        shaderLib->get("Rendering/multiGpuCompositeAccumulator.frag"));
    ::Rendering::Objects::Array2d<unsigned int> clearData(width, height, 0);
    _clearPboPtr = rsrcMgr->createPixelBuffer2d(
        width, height, GL_RED_INTEGER, GL_UNSIGNED_INT, clearData.getDataPtr());
  } else if (depth > _accumulationCpTextureArray->getDepth()) {
    currRenderer = GLRenderer::getCurrentThreadRenderer();
    if ((resetRenderer = (currRenderer != _rendererPtr.get()))) {
      _rendererPtr->makeActiveOnCurrentThread();
    }
    CudaStateGuard cudaStateGuard(_rendererPtr, cudaCtxVector[gpuIdx]);

    destroyCudaGraphicsResource(gpuId, _accumulationCpRsrc);
    _accumulationCpTextureArray->resize(depth);
    _accumulationCpRsrc =
        initCudaGraphicsResource(gpuId,
                                 _accumulationCpTextureArray->getId(),
                                 _accumulationCpTextureArray->getTarget(),
                                 CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);

    _accumulationTextureArray->resize(depth);
  }

  CHECK(_accumulationCpTextureArray && _accumulationTextureArray && _accumulatorShader &&
        _clearPboPtr &&
        _accumulationCpTextureArray->getWidth() ==
            _accumulationTextureArray->getWidth() &&
        _accumulationCpTextureArray->getHeight() ==
            _accumulationTextureArray->getHeight() &&
        _accumulationCpTextureArray->getDepth() == _accumulationTextureArray->getDepth());

  if (resetRenderer) {
    if (currRenderer) {
      currRenderer->makeActiveOnCurrentThread();
    } else {
      _rendererPtr->makeInactive();
    }
  }
#endif
}

void EglQueryRenderCompositorImpl::_cleanupAccumResources() {
#ifdef HAVE_CUDA
  GLRenderer* currRenderer;
  bool resetRenderer = false;

  // TODO(croot): should we cleanup any expired weak ptrs?
  size_t maxSize = 0;
  for (auto& itr : _consumedRsrcs) {
    for (int i = static_cast<int>(itr.second.accumTextures.size()) - 1;
         i >= static_cast<int>(maxSize);
         --i) {
      if (!itr.second.accumTextures[i].isEmpty() && i >= static_cast<int>(maxSize)) {
        maxSize = i + 1;
        break;
      }
    }
  }

  if (maxSize == 0) {
    currRenderer = GLRenderer::getCurrentThreadRenderer();
    if ((resetRenderer = (currRenderer != _rendererPtr.get()))) {
      _rendererPtr->makeActiveOnCurrentThread();
    }

    auto gpuId = _rendererPtr->getGpuId();
    auto gpuIdx = gpuId - _startGpuId;
    auto& cudaCtxVector = _cudaMgr->getDeviceContexts();
    CudaStateGuard cudaStateGuard(_rendererPtr, cudaCtxVector[gpuIdx]);

    destroyCudaGraphicsResource(gpuId, _accumulationCpRsrc);
    _accumulationCpTextureArray = nullptr;

    _accumulationTextureArray = nullptr;
    _accumulatorShader = nullptr;
    _clearPboPtr = nullptr;
  } else {
    CHECK(_accumulationCpTextureArray && _accumulationTextureArray &&
          _accumulationCpTextureArray->getDepth() ==
              _accumulationTextureArray->getDepth())
        << "accumulation cp texture array size: "
        << (_accumulationCpTextureArray ? _accumulationTextureArray->getDepth() : 0)
        << ", final accumulation texture array size: "
        << (_accumulationTextureArray ? _accumulationTextureArray->getDepth() : 0);

    currRenderer = GLRenderer::getCurrentThreadRenderer();
    auto& cudaCtxVector = _cudaMgr->getDeviceContexts();
    if (maxSize != _accumulationCpTextureArray->getDepth()) {
      if ((resetRenderer = (currRenderer != _rendererPtr.get()))) {
        _rendererPtr->makeActiveOnCurrentThread();
      }

      auto gpuId = _rendererPtr->getGpuId();
      auto gpuIdx = gpuId - _startGpuId;
      CudaStateGuard cudaStateGuard(_rendererPtr, cudaCtxVector[gpuIdx]);
      destroyCudaGraphicsResource(gpuId, _accumulationCpRsrc);
      _accumulationCpTextureArray->resize(maxSize);
      _accumulationCpRsrc =
          initCudaGraphicsResource(gpuId,
                                   _accumulationCpTextureArray->getId(),
                                   _accumulationCpTextureArray->getTarget(),
                                   CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);

      _accumulationTextureArray->resize(maxSize);
    }
  }

  if (resetRenderer) {
    if (currRenderer) {
      currRenderer->makeActiveOnCurrentThread();
    } else {
      _rendererPtr->makeInactive();
    }
  }
#endif
}

void EglQueryRenderCompositorImpl::registerAccumulatorTexture(GLTexture2dShPtr& tex,
                                                              size_t accumIdx,
                                                              size_t numTexturesInArray) {
  // TODO(croot): make thread safe?

  CHECK(accumIdx < numTexturesInArray);

  _initAccumResources(getWidth(), getHeight(), numTexturesInArray);

  auto gpuId = tex->getGLRenderer()->getGpuId();

  auto itr = _consumedRsrcs.find(gpuId);
  if (itr == _consumedRsrcs.end()) {
    auto rtn = _consumedRsrcs.emplace(
        std::piecewise_construct, std::forward_as_tuple(gpuId), std::forward_as_tuple());
    CHECK(rtn.second);
    itr = rtn.first;
  }

  for (auto& curritr : _consumedRsrcs) {
    if (numTexturesInArray > curritr.second.accumTextures.size()) {
      curritr.second.accumTextures.resize(numTexturesInArray);
    }
  }

  // TODO(croot): should we be careful and check to see if the tex has already been added?
  itr->second.accumTextures[accumIdx].set(tex);
}

void EglQueryRenderCompositorImpl::unregisterAccumulatorTexture(
    const ::Rendering::GL::Resources::GLTexture2dShPtr& tex,
    size_t accumIdx) {
  // TODO(croot): if the tex is not found at the accumIdx, should we indicate where it
  // can be found?

  // TODO(croot): make thread safe?

  auto gpuId = tex->getGLRenderer()->getGpuId();
  auto itr = _consumedRsrcs.find(gpuId);
  CHECK(itr != _consumedRsrcs.end() && accumIdx < itr->second.accumTextures.size() &&
        itr->second.accumTextures[accumIdx].txPtr == tex.get());

  itr->second.accumTextures[accumIdx].empty();
  _cleanupAccumResources();
}

void EglQueryRenderCompositorImpl::unregisterAllAccumulatorTextures() {
  // TODO(croot): This should currently only be called when the server is shutting down,
  // so we shouldn't have to worry about unregistering the cuda graphics resources.
  // But if we need to worry about proper unregistering of the cuda graphics resource,
  // even on shutdown, then we need to make the _cudaMtr pointer a shared resource
  // as that can otherwise be destroyed before we reach here and results in a segfault
  // when trying to access it in some way.

  // So this is a noop because this object's destructor will take care of cleanup.
}

void EglQueryRenderCompositorImpl::_postPassPerGpuCB(
    ::Rendering::GL::GLRenderer* renderer,
    QueryFramebufferShPtr& framebufferPtr,
    const size_t width,
    const size_t height,
    const bool doHitTest,
    const bool doDepthTest,
    const int gpuCnt,
    ScaleShPtr& accumulatorScalePtr,
    const int accumulatorCnt) {
#ifdef HAVE_CUDA
  // TODO(croot): do we need to do a flush/finish before copying?
  // or will the copy take care of that for us?

  // NOTE: the cuda context for the gpu this composite is going to run on
  // should've been made current already

  auto srcGpuId = renderer->getGpuId();
  auto dstGpuId = _rendererPtr->getGpuId();
  auto srcGpuIdx = srcGpuId - _startGpuId;
  auto dstGpuIdx = dstGpuId - _startGpuId;

  auto rsrcItr = _consumedRsrcs.find(srcGpuId);
  CHECK(rsrcItr != _consumedRsrcs.end());

  const auto numSamples = getNumSamples();

  CHECK(_qrmPerGpuDataPtr);
  auto perGpuItem = _qrmPerGpuDataPtr->find(srcGpuId);
  CHECK(perGpuItem != _qrmPerGpuDataPtr->end());

  auto& cudaCtxVector = _cudaMgr->getDeviceContexts();
  std::unique_ptr<CudaStateGuard> localCudaStateGuard;

  if (accumulatorScalePtr) {
    CHECK(_accumulationCpTextureArray && _accumulationTextureArray);
    CHECK_EQ(_accumulationCpTextureArray->getDepth(),
             _accumulationTextureArray->getDepth());
    _rendererPtr->makeActiveOnCurrentThread();
    _rndrCudaStateGuard->mapCudaRsrc(_accumulationCpRsrc);

    renderer->makeActiveOnCurrentThread();
    auto& textures =
        accumulatorScalePtr->getAccumulatorTextureArrayRef(renderer->getGpuId());
    CHECK(textures.size() <= _accumulationCpTextureArray->getDepth() &&
          textures.size() <= rsrcItr->second.accumTextures.size());

    localCudaStateGuard.reset(new CudaStateGuard((*perGpuItem)->getGLRendererShPtr(),
                                                 cudaCtxVector[srcGpuIdx]));
    for (size_t i = 0; i < textures.size(); ++i) {
      auto txWidth = textures[i]->getWidth();
      auto txHeight = textures[i]->getHeight();
      CHECK(txWidth <= _accumulationCpTextureArray->getWidth() &&
            txHeight <= _accumulationCpTextureArray->getHeight() &&
            txWidth <= _accumulationTextureArray->getWidth() &&
            txHeight <= _accumulationTextureArray->getHeight() && width <= txWidth &&
            height <= txHeight);
      CHECK(rsrcItr->second.accumTextures[i].txPtr == textures[i].get());

      // NOTE: we're initializing and destroying the cuda graphics resource
      // for the accumulation count textures as they can be routinely resized,
      // and they need to be unregistered during resizing.
      // We don't know coming in whether those textures are going to be resized,
      // so we need to remove that dependency.
      // TODO(croot): to avert this init/destroy loop here, we could create a
      // QueryTexture object, much like QueryBuffer, that handles the CUDA mapping
      // and remove that resource management from here.
      rsrcItr->second.accumTextures[i].txCudaRsrc =
          initCudaGraphicsResource(srcGpuId,
                                   textures[i]->getId(),
                                   textures[i]->getTarget(),
                                   CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY);

      copyTextureToTextureArray(*localCudaStateGuard,
                                cudaCtxVector[srcGpuIdx],
                                srcGpuId,
                                rsrcItr->second.accumTextures[i].txCudaRsrc,
                                cudaCtxVector[dstGpuIdx],
                                dstGpuId,
                                _accumulationCpRsrc,
                                i,
                                width,
                                height,
                                sizeof(unsigned int),
                                false);

      localCudaStateGuard->unmapCudaRsrc(rsrcItr->second.accumTextures[i].txCudaRsrc);
      destroyCudaGraphicsResource(srcGpuId, rsrcItr->second.accumTextures[i].txCudaRsrc);
    }
    localCudaStateGuard = nullptr;

    // TODO(croot): this extra pass here could be a bottleneck.
    // Decided to do it this way because otherwise we'd have to create
    // a texture array for each accumulator texture per gpu, which
    // could be a memory hog depending on how many gpus and how
    // many accumulator textures.
    _rendererPtr->makeActiveOnCurrentThread();
    _rndrCudaStateGuard->unmapCudaRsrc(_accumulationCpRsrc);

    // clear out the accumulation texture the first time
    if (accumulatorCnt == 0 && gpuCnt == 0) {
      _accumulationTextureArray->copyPixelsFromPixelBuffer(_clearPboPtr);
    }

    // deactivate writing to the id/depth buffers - do that by disabling hit/depth
    // on the fbo before binding
    const auto currHitTest = _framebufferPtr->doHitTest();
    const auto currDepthTest = _framebufferPtr->doDepthTest();
    _framebufferPtr->setHitTest(false);
    _framebufferPtr->setDepthTest(false);
    _framebufferPtr->bindToRenderer(_rendererPtr.get());
    _rendererPtr->bindShader(_accumulatorShader);
    _accumulatorShader->setSamplerTextureImageUnit("accumulatorSampler", GL_TEXTURE0);
    _accumulatorShader->setSamplerAttribute("accumulatorSampler",
                                            _accumulationCpTextureArray);
    _accumulatorShader->setImageLoadStoreAttribute("inTxPixelCounter",
                                                   _accumulationTextureArray);
    _accumulatorShader->setUniformAttribute("numAccumTextures", textures.size());
    _rendererPtr->bindVertexArray(_vao);

    // NOTE: the blend equations should have been set in QueryRenderer
    _rendererPtr->enable(GL_BLEND);

    // no multisampling, so force-disable any sample shading
    const auto multisampleEnabled = _rendererPtr->getAttr<bool>(GL_MULTISAMPLE);
    _rendererPtr->disable(GL_MULTISAMPLE);

    _rendererPtr->setViewport(0, 0, width, height);

    _rendererPtr->drawVertexBuffers(GL_TRIANGLE_STRIP);

    // TODO(croot): push/pop state
    _rendererPtr->setEnabled(GL_MULTISAMPLE, multisampleEnabled);

    // reset framebuffer hit/depth settings
    _framebufferPtr->setHitTest(currHitTest);
    _framebufferPtr->setDepthTest(currDepthTest);
  } else {
    _rendererPtr->makeActiveOnCurrentThread();
    for (size_t i = 0; i < numSamples; ++i) {
      _rndrCudaStateGuard->mapCudaRsrc(_rgbaRsrcs[i]);
    }

    renderer->makeActiveOnCurrentThread();
    localCudaStateGuard.reset(new CudaStateGuard((*perGpuItem)->getGLRendererShPtr(),
                                                 cudaCtxVector[srcGpuIdx]));
    auto rgbaTex = framebufferPtr->getGLTexture2d(FboColorBuffer::COLOR_BUFFER);
    CHECK(rgbaTex);
    CHECK_EQ(rgbaTex->getNumSamples(), numSamples);

    if (numSamples == 1) {
      auto rgbaRsrc = rsrcItr->second.rgbaTextures.find(rgbaTex.get());
      CHECK(rgbaRsrc != rsrcItr->second.rgbaTextures.end());
      auto rgbaCudaRsrc = rgbaRsrc->txCudaRsrc;

      copyTextureToTextureArray(*localCudaStateGuard,
                                cudaCtxVector[srcGpuIdx],
                                srcGpuId,
                                rgbaCudaRsrc,
                                cudaCtxVector[dstGpuIdx],
                                dstGpuId,
                                _rgbaRsrcs[0],
                                gpuCnt,
                                width,
                                height,
                                4);
    } else {
      auto smaaPass = (*perGpuItem)->getSMAAPassPtr();
      auto glFramebuffer = framebufferPtr->getGLFramebuffer();
      smaaPass->runSeparateMSPass(width, height, renderer, glFramebuffer);
      for (size_t i = 0; i < rsrcItr->second.rgbaSamplesRsrcs.size(); ++i) {
        copyTextureToTextureArray(*localCudaStateGuard,
                                  cudaCtxVector[srcGpuIdx],
                                  srcGpuId,
                                  rsrcItr->second.rgbaSamplesRsrcs[i],
                                  cudaCtxVector[dstGpuIdx],
                                  dstGpuId,
                                  _rgbaRsrcs[i],
                                  gpuCnt,
                                  width,
                                  height,
                                  4);
      }
    }
  }

  if (doHitTest) {
    std::vector<CUgraphicsResource> rsrcs = {_id1ARsrc, _id2Rsrc};
    if (_id1BRsrc) {
      rsrcs.push_back(_id1BRsrc);
    }
    _rendererPtr->makeActiveOnCurrentThread();
    _rndrCudaStateGuard->mapCudaRsrcs(rsrcs);

    renderer->makeActiveOnCurrentThread();
    if (!localCudaStateGuard) {
      localCudaStateGuard.reset(new CudaStateGuard((*perGpuItem)->getGLRendererShPtr(),
                                                   cudaCtxVector[srcGpuIdx]));
    }

    GLTexture2dShPtr id1ATex, id1BTex, id2Tex;
    CUgraphicsResource id1ACudaRsrc, id1BCudaRsrc, id2CudaRsrc;
    if (numSamples > 1) {
      auto aaFbo = (*perGpuItem)->getAntiAliasingFramebuffer();
      framebufferPtr->blitToFramebuffer(
          *(aaFbo), 0, 0, width, height, false, true, false);
      id1ATex = aaFbo->getGLTexture2d(FboColorBuffer::ID1A_BUFFER);
      id1BTex = aaFbo->getGLTexture2d(FboColorBuffer::ID1B_BUFFER);
      id2Tex = aaFbo->getGLTexture2d(FboColorBuffer::ID2_BUFFER);
      CHECK(id1ATex && id2Tex);
      id1ACudaRsrc = rsrcItr->second.id1ABlitRsrc;
      if (id1BTex) {
        id1BCudaRsrc = rsrcItr->second.id1BBlitRsrc;
      }
      id2CudaRsrc = rsrcItr->second.id2BlitRsrc;
    } else {
      id1ATex = framebufferPtr->getGLTexture2d(FboColorBuffer::ID1A_BUFFER);
      id1BTex = framebufferPtr->getGLTexture2d(FboColorBuffer::ID1B_BUFFER);
      id2Tex = framebufferPtr->getGLTexture2d(FboColorBuffer::ID2_BUFFER);
      CHECK(id1ATex && id2Tex);

      auto id1ARsrc = rsrcItr->second.id1ATextures.find(id1ATex.get());
      CHECK(id1ARsrc != rsrcItr->second.id1ATextures.end());
      id1ACudaRsrc = id1ARsrc->txCudaRsrc;

      if (id1BTex) {
        auto id1BRsrc = rsrcItr->second.id1BTextures.find(id1BTex.get());
        CHECK(id1BRsrc != rsrcItr->second.id1BTextures.end());
        id1BCudaRsrc = id1BRsrc->txCudaRsrc;
      }
      auto id2Rsrc = rsrcItr->second.id2Textures.find(id2Tex.get());
      CHECK(id2Rsrc != rsrcItr->second.id2Textures.end());
      id2CudaRsrc = id2Rsrc->txCudaRsrc;
    }

    copyTextureToTextureArray(*localCudaStateGuard,
                              cudaCtxVector[srcGpuIdx],
                              srcGpuId,
                              id1ACudaRsrc,
                              cudaCtxVector[dstGpuIdx],
                              dstGpuId,
                              _id1ARsrc,
                              gpuCnt,
                              width,
                              height,
                              sizeof(unsigned int));

    if (id1BTex) {
      copyTextureToTextureArray(*localCudaStateGuard,
                                cudaCtxVector[srcGpuIdx],
                                srcGpuId,
                                id1BCudaRsrc,
                                cudaCtxVector[dstGpuIdx],
                                dstGpuId,
                                _id1BRsrc,
                                gpuCnt,
                                width,
                                height,
                                sizeof(unsigned int));
    }

    copyTextureToTextureArray(*localCudaStateGuard,
                              cudaCtxVector[srcGpuIdx],
                              srcGpuId,
                              id2CudaRsrc,
                              cudaCtxVector[dstGpuIdx],
                              dstGpuId,
                              _id2Rsrc,
                              gpuCnt,
                              width,
                              height,
                              sizeof(int));
  }

  if (_perPassGpuOverrideCB) {
    _perPassGpuOverrideCB(renderer,
                          framebufferPtr,
                          width,
                          height,
                          doHitTest,
                          doDepthTest,
                          gpuCnt,
                          accumulatorScalePtr,
                          accumulatorCnt);
  }

#else
  CHECK(false) << "Cuda is not enabled. It is required as EGL-based compositing relies "
                  "on CUDA to do cross-gpu copy "
                  "of texture memory";
#endif
}

void EglQueryRenderCompositorImpl::_compositePass(const std::set<GpuId>& renderUsedGpus,
                                                  const std::set<GpuId>& passUsedGpus,
                                                  const size_t width,
                                                  const size_t height,
                                                  const bool doHitTest,
                                                  const bool doDepthTest,
                                                  const int passCnt,
                                                  ScaleShPtr& accumulatorScalePtr) {
#ifdef HAVE_CUDA
  _rendererPtr->makeActiveOnCurrentThread();
  _rndrCudaStateGuard->unmapAllCudaRsrcs();

  _framebufferPtr->setHitTest(accumulatorScalePtr ? false : doHitTest);

  // TODO(croot): when full depth testing is supported, make sure to
  // do setDepthTest(doDepthTest)
  _framebufferPtr->setDepthTest(false);
  _framebufferPtr->bindToRenderer(_rendererPtr.get());

  _rendererPtr->setViewport(0, 0, width, height);
  if (passCnt == 0) {
    _rendererPtr->setClearColor(0, 0, 0, 0);
    _rendererPtr->clearAll();
  }

  if (accumulatorScalePtr) {
    // NOTE: the blend equations should have been set in QueryRenderer
    _rendererPtr->enable(GL_BLEND);

    if (!_passCompleteOverrideCB) {
      accumulatorScalePtr->renderAccumulation(
          _rendererPtr.get(), _rendererPtr->getGpuId(), _accumulationTextureArray);
    }

    if (!doHitTest) {
      // can just return at this point
      // TODO(croot): this may need to change at some point if
      // other things need to be rendered with an accumulation
      // Depth? Alternate rendering styles (i.e. stroking?)
      if (_passCompleteOverrideCB) {
        _passCompleteOverrideCB(renderUsedGpus,
                                passUsedGpus,
                                width,
                                height,
                                doHitTest,
                                doDepthTest,
                                passCnt,
                                accumulatorScalePtr);
      }
      return;
    }

    _framebufferPtr->setHitTest(doHitTest);
    // TODO(croot): when full depth testing is supported, make sure to
    // do setDepthTest(doDepthTest)
    _framebufferPtr->setDepthTest(false);
    _framebufferPtr->bindToRenderer(_rendererPtr.get());
  }

  _rendererPtr->bindShader(_shader);
  _rendererPtr->bindVertexArray(_vao);

  // we're doing the blending manually in the shader, so disable any blending here
  // TODO(croot): but what about multiple passes? Is this going to work then?
  // I think this will be a bug!!!!
  // _rendererPtr->disable(GL_BLEND);

  // When multi-sampling, we want to read from all the samples too,
  // so enable sample shading to enforce that.
  _rendererPtr->enable(GL_MULTISAMPLE);
  _shader->setSamplerArrayAttribute("rgbaArraySampler", _rgbaTextureArrays);
  _shader->setUniformAttribute("rgbaArraySize", renderUsedGpus.size());

  if (doHitTest) {
    CHECK(_id1ATextureArray->getDepth() == _id2TextureArray->getDepth());
    _shader->setSamplerAttribute("id1AArraySampler", _id1ATextureArray);
    if (_id1BTextureArray) {
      CHECK(_id1ATextureArray->getDepth() == _id1BTextureArray->getDepth());
      _shader->setSamplerAttribute("id1BArraySampler", _id1BTextureArray);
    }
    _shader->setSamplerAttribute("id2ArraySampler", _id2TextureArray);
    _shader->setUniformAttribute("idArraySize", renderUsedGpus.size());
    _shader->setUniformAttribute("idBArraySize",
                                 (_id1BTextureArray ? renderUsedGpus.size() : 0));
  } else {
    _shader->setUniformAttribute("idArraySize", 0);
  }

  _shader->setUniformAttribute("passIdx", passCnt);

  _shader->setSubroutine(
      "Compositor", (accumulatorScalePtr ? "compositeAccumulatorIds" : "compositeColor"));
  _rendererPtr->drawVertexBuffers(GL_TRIANGLE_STRIP);

  if (_passCompleteOverrideCB) {
    _passCompleteOverrideCB(renderUsedGpus,
                            passUsedGpus,
                            width,
                            height,
                            doHitTest,
                            doDepthTest,
                            passCnt,
                            accumulatorScalePtr);
  }
#endif
}

void EglQueryRenderCompositorImpl::render(QueryRenderer* queryRenderer,
                                          const std::set<GpuId>& usedGpus,
                                          PerPassGpuCBFunc perPassGpuOverrideCB,
                                          PassCompleteCBFunc passCompleteOverrideCB) {
#ifdef HAVE_CUDA
  QueryRendererContext* ctx = queryRenderer->getContext();

  ScopeGuard compositeStateHolder = [this] {
    _perPassGpuOverrideCB = nullptr;
    _passCompleteOverrideCB = nullptr;
    _qrmPerGpuDataPtr = nullptr;
  };

  _qrmPerGpuDataPtr = ctx->getRootGpuCache()->perGpuData;

  const auto doHitTest = ctx->doHitTest();
  // const auto doDepthTest = ctx->doDepthTest();
  const auto doMultiSample = getNumSamples() > 1;

  if (_rebuildCudaConsumedRsrcs) {
    auto& cudaCtxVector = _cudaMgr->getDeviceContexts();
    for (auto& itr : _consumedRsrcs) {
      auto perGpuItem = _qrmPerGpuDataPtr->find(itr.first);
      CHECK(perGpuItem != _qrmPerGpuDataPtr->end());
      (*perGpuItem)->makeActiveOnCurrentThread();
      auto gpuIdx = itr.first - _startGpuId;
      CudaStateGuard cudaStateGuard((*perGpuItem)->getGLRendererShPtr(),
                                    cudaCtxVector[gpuIdx]);

      if (doMultiSample) {
        auto smaaPass = (*perGpuItem)->getSMAAPassPtr();
        CHECK_EQ(smaaPass->getNumSamples(), getNumSamples());
        auto& msTextures = smaaPass->getSeparateMSTextures();
        CHECK_EQ(msTextures.size(), getNumSamples());
        itr.second.rgbaSamplesRsrcs.resize(msTextures.size());
        for (size_t i = 0; i < msTextures.size(); ++i) {
          itr.second.rgbaSamplesRsrcs[i] =
              initCudaGraphicsResource(itr.first,
                                       msTextures[i]->getId(),
                                       msTextures[i]->getTarget(),
                                       CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY);
        }
        if (doHitTest) {
          auto aaFbo = (*perGpuItem)->getAntiAliasingFramebuffer();
          auto id1ATex = aaFbo->getGLTexture2d(FboColorBuffer::ID1A_BUFFER);
          if (id1ATex) {
            itr.second.id1ABlitRsrc =
                initCudaGraphicsResource(itr.first,
                                         id1ATex->getId(),
                                         id1ATex->getTarget(),
                                         CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY);
          }
          auto id1BTex = aaFbo->getGLTexture2d(FboColorBuffer::ID1B_BUFFER);
          if (id1BTex) {
            itr.second.id1BBlitRsrc =
                initCudaGraphicsResource(itr.first,
                                         id1BTex->getId(),
                                         id1BTex->getTarget(),
                                         CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY);
          }
          auto id2Tex = aaFbo->getGLTexture2d(FboColorBuffer::ID2_BUFFER);
          if (id2Tex) {
            itr.second.id2BlitRsrc =
                initCudaGraphicsResource(itr.first,
                                         id2Tex->getId(),
                                         id2Tex->getTarget(),
                                         CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY);
          }
        }
      } else {
        for (auto rsrcItr = itr.second.rgbaTextures.begin();
             rsrcItr != itr.second.rgbaTextures.end();
             rsrcItr++) {
          CHECK(!rsrcItr->txWkPtr.expired());
          itr.second.rgbaTextures.modify(rsrcItr,
                                         UpdateCudaRsrc(initCudaGraphicsResource(
                                             itr.first,
                                             rsrcItr->txPtr->getId(),
                                             rsrcItr->txPtr->getTarget(),
                                             CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY)));
        }

        for (auto rsrcItr = itr.second.id1ATextures.begin();
             rsrcItr != itr.second.id1ATextures.end();
             rsrcItr++) {
          CHECK(!rsrcItr->txWkPtr.expired());
          itr.second.id1ATextures.modify(rsrcItr,
                                         UpdateCudaRsrc(initCudaGraphicsResource(
                                             itr.first,
                                             rsrcItr->txPtr->getId(),
                                             rsrcItr->txPtr->getTarget(),
                                             CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY)));
        }

        for (auto rsrcItr = itr.second.id1BTextures.begin();
             rsrcItr != itr.second.id1BTextures.end();
             rsrcItr++) {
          CHECK(!rsrcItr->txWkPtr.expired());
          itr.second.id1BTextures.modify(rsrcItr,
                                         UpdateCudaRsrc(initCudaGraphicsResource(
                                             itr.first,
                                             rsrcItr->txPtr->getId(),
                                             rsrcItr->txPtr->getTarget(),
                                             CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY)));
        }

        for (auto rsrcItr = itr.second.id2Textures.begin();
             rsrcItr != itr.second.id2Textures.end();
             rsrcItr++) {
          CHECK(!rsrcItr->txWkPtr.expired());
          itr.second.id2Textures.modify(rsrcItr,
                                        UpdateCudaRsrc(initCudaGraphicsResource(
                                            itr.first,
                                            rsrcItr->txPtr->getId(),
                                            rsrcItr->txPtr->getTarget(),
                                            CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY)));
        }
      }
      // TODO(croot): handle depth
    }
    _rebuildCudaConsumedRsrcs = false;
  }

  CudaStateGuard cudaCtxGuard(this);
  _rndrCudaStateGuard = &cudaCtxGuard;

  GLTexture2dShPtr rgbaTex, idTex, id2Tex;
  GLRenderbufferShPtr depthRbo;

  size_t numFbos = 0;
  for (auto& itr : _consumedRsrcs) {
    auto rgbaSz = itr.second.rgbaTextures.size();
    numFbos += rgbaSz;
    if (doHitTest) {
      CHECK(itr.second.id1ATextures.size() == rgbaSz);
      if (_id1BTextureArray) {
        CHECK(itr.second.id1BTextures.size() == rgbaSz);
      }
      CHECK(itr.second.id2Textures.size() == rgbaSz);
    }
  }
  auto gpuId = _rendererPtr->getGpuId();
  CHECK(_rgbaTextureArrays.size() && numFbos);
  for (size_t i = 0; i < _rgbaTextureArrays.size(); ++i) {
    if (_rgbaTextureArrays[i]->getDepth() != numFbos) {
      _rendererPtr->makeActiveOnCurrentThread();
      destroyCudaGraphicsResource(gpuId, _rgbaRsrcs[i]);
      _rgbaTextureArrays[i]->resize(numFbos);
      _rgbaRsrcs[i] = initCudaGraphicsResource(gpuId,
                                               _rgbaTextureArrays[i]->getId(),
                                               _rgbaTextureArrays[i]->getTarget(),
                                               CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
      CHECK(numFbos == _rgbaTextureArrays[i]->getDepth());
    }
  }

  if (doHitTest) {
    CHECK(_id1ATextureArray && _id2TextureArray);
    if (_id1ATextureArray->getDepth() != numFbos) {
      _rendererPtr->makeActiveOnCurrentThread();
      destroyCudaGraphicsResource(gpuId, _id1ARsrc);
      _id1ATextureArray->resize(numFbos);
      _id1ARsrc = initCudaGraphicsResource(gpuId,
                                           _id1ATextureArray->getId(),
                                           _id1ATextureArray->getTarget(),
                                           CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
      CHECK(numFbos == _id1ATextureArray->getDepth());
    }

    if (_id1BTextureArray && _id1BTextureArray->getDepth() != numFbos) {
      _rendererPtr->makeActiveOnCurrentThread();
      destroyCudaGraphicsResource(gpuId, _id1BRsrc);
      _id1BTextureArray->resize(numFbos);
      _id1BRsrc = initCudaGraphicsResource(gpuId,
                                           _id1BTextureArray->getId(),
                                           _id1BTextureArray->getTarget(),
                                           CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
      CHECK(numFbos == _id1BTextureArray->getDepth());
    }

    if (_id2TextureArray->getDepth() != numFbos) {
      _rendererPtr->makeActiveOnCurrentThread();
      destroyCudaGraphicsResource(gpuId, _id2Rsrc);
      _id2TextureArray->resize(numFbos);
      _id2Rsrc = initCudaGraphicsResource(gpuId,
                                          _id2TextureArray->getId(),
                                          _id2TextureArray->getTarget(),
                                          CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
      CHECK(numFbos == _id2TextureArray->getDepth());
    }
  }
  // if (doDepthTest) {
  //   CHECK(_rbos.size() == _)
  // }

  // store the overide callbacks
  _perPassGpuOverrideCB = perPassGpuOverrideCB;
  _passCompleteOverrideCB = passCompleteOverrideCB;

  QueryRenderer::renderPasses(_qrmPerGpuDataPtr,
                              ctx,
                              usedGpus,
                              std::bind(&EglQueryRenderCompositorImpl::_postPassPerGpuCB,
                                        this,
                                        std::placeholders::_1,
                                        std::placeholders::_2,
                                        std::placeholders::_3,
                                        std::placeholders::_4,
                                        std::placeholders::_5,
                                        std::placeholders::_6,
                                        std::placeholders::_7,
                                        std::placeholders::_8,
                                        std::placeholders::_9),
                              std::bind(&EglQueryRenderCompositorImpl::_compositePass,
                                        this,
                                        std::placeholders::_1,
                                        std::placeholders::_2,
                                        std::placeholders::_3,
                                        std::placeholders::_4,
                                        std::placeholders::_5,
                                        std::placeholders::_6,
                                        std::placeholders::_7,
                                        std::placeholders::_8));
#endif
}

}  // namespace EGL
}  // namespace Impl
}  // namespace QueryRenderer
