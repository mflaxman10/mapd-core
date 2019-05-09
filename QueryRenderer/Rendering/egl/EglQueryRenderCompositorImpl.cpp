#include "../../Scales/BaseScale.h"
#include "../../Scales/ScaleAccumRender.h"

#include "../../Scales/ScaleDomainRangeData.h"

#include <GfxDriver/Drivers/GL/GLResourceManager.h>
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/Drivers/GL/egl/EglDisplayManager.h>
#include <GfxDriver/Enums.h>
#include <GfxDriver/RenderError.h>
#include <GfxDriver/ShaderCompiler/ShaderManager.h>

#include "../../QueryRenderManager.h"
#include "../../QueryRenderer.h"
#include "../../QueryRendererContext.h"
#include "../QueryFramebuffer.h"
#include "../QueryRenderSMAAPass.h"
#include "EglQueryRenderCompositorImpl.h"

#include <QueryRenderer/ResourceTracking.h>

#include <Shared/scope.h>

#include <boost/algorithm/string/replace.hpp>

#ifdef HAVE_CUDA
#include "../../Utils/CudaUtils.h"
#if CUDA_VERSION < 10010
using namespace gl;  // note, we need to do this before importing from cudaGL.h
#endif               // CUDA_VERSION < 10010
#include <cudaGL.h>
#endif  // HAVE_CUDA

namespace QueryRenderer {
namespace Impl {
namespace EGL {

// TODO(scb) Once we can count on glslang, use a header with defines
// for selection and make it sharable between with the shader and standard
// compositor which uses the same selection method
#define COMP_FUNC_COLOR_SELECTOR 0
#define COMP_FUNC_ID_SELECTOR 1

using ::GfxDriver::DeviceContext;
using ::GfxDriver::PixelFormat;
using ::GfxDriver::ShaderManager;
using ::GfxDriver::GL::GLInterleavedBufferLayout;
using ::GfxDriver::GL::GLInterleavedBufferLayoutShPtr;
using ::GfxDriver::GL::GLResourceManager;
using ::GfxDriver::GL::GLShaderShPtr;
using ::GfxDriver::GL::GLTexture2d;
using ::GfxDriver::GL::GLVertexArrayShPtr;
using ::GfxDriver::GL::GLVertexBufferShPtr;
using ::GfxDriver::GL::OpenGLContext;
using ::GfxDriver::GL::OpenGLContextShPtr;

using ::GfxDriver::GL::GLTexture2dSampleProps;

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
    const gl::GLenum glTarget,
    unsigned int usageFlags = CU_GRAPHICS_REGISTER_FLAGS_NONE) {
  CUdevice ctxDevice;

  CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&ctxDevice), gpuId);

  RUNTIME_EX_ASSERT(ctxDevice == static_cast<int>(gpuId),
                    "Invalid cuda context when registering a texture for egl "
                    "compositing. GL resource gpu id: " +
                        std::to_string(gpuId) + " does not match cuda device id: " +
                        std::to_string(ctxDevice) + ".");

  CUgraphicsResource rsrc;
  auto result = cuGraphicsGLRegisterImage(
      &rsrc, glTexId, static_cast<GLenum>(glTarget), usageFlags);

  if (result == CUDA_ERROR_UNKNOWN || result == CUDA_ERROR_NOT_SUPPORTED) {
    throw ::GfxDriver::OutOfGpuMemoryError(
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

  if (cudaRsrc) {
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
    cudaRsrc = 0;
  }
}
}  // namespace
#endif

EglQueryRenderCompositorImpl::CudaStateGuard::CudaStateGuard(
    EglQueryRenderCompositorImpl* currCompositor)
    : deviceContext(currCompositor->getDeviceContext()) {
#ifdef HAVE_CUDA
  const auto gpuId = deviceContext.getGpuId();
  auto gpuIdx = gpuId - currCompositor->_startGpuId;
  auto& cudaCtxVector = currCompositor->_cudaMgr->getDeviceContexts();
  ctx = cudaCtxVector[gpuIdx];
  CHECK_RENDER_CUDA_ERRORS(cuCtxPushCurrent(ctx), gpuId);
#endif
}

EglQueryRenderCompositorImpl::CudaStateGuard::CudaStateGuard(
    const DeviceContext& deviceContext_,
    const CUcontext& ctx)
    : deviceContext(deviceContext_), ctx(ctx) {
#ifdef HAVE_CUDA
  CHECK_RENDER_CUDA_ERRORS(cuCtxPushCurrent(ctx), deviceContext.getGpuId());
#endif
}

EglQueryRenderCompositorImpl::CudaStateGuard::~CudaStateGuard() {
#ifdef HAVE_CUDA
  if (mappedCudaRsrcs.size()) {
    DeviceContext::ContextGuard ctx_guard(&deviceContext, true);

    unmapAllCudaRsrcs();
  }
  CHECK_RENDER_CUDA_ERRORS(cuCtxPopCurrent(0), deviceContext.getGpuId());
#endif
}

void EglQueryRenderCompositorImpl::CudaStateGuard::mapCudaRsrc(
    CUgraphicsResource& cudaRsrc) {
#ifdef HAVE_CUDA
  if (mappedCudaRsrcs.find(cudaRsrc) == mappedCudaRsrcs.end()) {
    std::unique_ptr<CudaStateGuard>
        newGuard;  // used if we need to reset the cuda context
    CUdevice currDev;
    const auto gpuId = deviceContext.getGpuId();
    CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&currDev), gpuId);
    if (currDev != static_cast<int>(gpuId)) {
      newGuard = std::make_unique<CudaStateGuard>(deviceContext, ctx);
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
    const auto gpuId = deviceContext.getGpuId();
    CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&currDev), gpuId);
    if (currDev != static_cast<int>(gpuId)) {
      newGuard = std::make_unique<CudaStateGuard>(deviceContext, ctx);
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
    const auto gpuId = deviceContext.getGpuId();
    CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&currDev), gpuId);
    if (currDev != static_cast<int>(gpuId)) {
      newGuard = std::make_unique<CudaStateGuard>(deviceContext, ctx);
    }

    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsUnmapResources(1, &cudaRsrc, 0), gpuId, errAppendStr);
    mappedCudaRsrcs.erase(itr);
  }
#endif
}

void EglQueryRenderCompositorImpl::CudaStateGuard::unmapAllCudaRsrcs() {
#ifdef HAVE_CUDA
  const auto gpuId = deviceContext.getGpuId();
  for (auto rsrc : mappedCudaRsrcs) {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsUnmapResources(1, &rsrc, 0), gpuId, errAppendStr);
  }
  mappedCudaRsrcs.clear();
#endif
}

const int EglQueryRenderCompositorImpl::maxAccumColors = static_cast<int>(
    ScaleAccumRender::convertNumTexturesToNumVals(ScaleAccumRender::maxTextures,
                                                  AccumulatorType::kBlend));

EglQueryRenderCompositorImpl::EglQueryRenderCompositorImpl(
    QueryRenderManager* prnt,
    const DeviceContext& deviceContext,
    const size_t width,
    const size_t height,
    const size_t numSamples,
    const bool doHitTest,
    const bool doDepthTest,
    const bool doStencil)
    : QueryRenderCompositorImpl(prnt,
                                deviceContext,
                                width,
                                height,
                                numSamples,
                                doHitTest,
                                doDepthTest,
                                doStencil)
    , _startGpuId(prnt->getStartGpuId())
    , _deviceContext(deviceContext)
    , _id1ATextureArray(nullptr)
    , _id1ARsrc(0)
    , _id1BTextureArray(nullptr)
    , _id1BRsrc(0)
    , _id2TextureArray(nullptr)
    , _id2Rsrc(0)
    , _accumulationTextureArray(nullptr)
    , _accumulationCpTextureArray(nullptr)
    , _accumulationCpRsrc(0)
    , _rebuildCudaConsumedRsrcs(false) {
#ifdef HAVE_CUDA
  _cudaMgr = prnt->getCudaMgr();
  _initResources(prnt);
#endif
}

void EglQueryRenderCompositorImpl::_initResources(
    QueryRenderManager* queryRenderManager) {
#ifdef HAVE_CUDA
  auto gpuId = _deviceContext.getGpuId();
  DeviceContext::ContextGuard ctx_guard(&_deviceContext, false);
  auto glContext = OpenGLContext::getGLFromDevice(_deviceContext);
  auto& rsrcMgr = glContext->getResourceManager();
  auto& shaderMgr = queryRenderManager->getShaderManager();

  std::string fragSrc;

  const auto numSamples = getNumSamples();
  bool doMultiSample = (numSamples > 1);

  std::string fragTemplate = doMultiSample ? "Rendering/egl/eglMultiGpuComposite.frag"
                                           : "Rendering/multiGpuComposite.frag";

  auto builders = shaderMgr.createSharedBuilderVector(
      {{std::string("Rendering/fullScreenTriangle.vert"),
        GfxDriver::ShaderStage::kVertex},
       {fragTemplate, GfxDriver::ShaderStage::kFragment}});

  if (doMultiSample) {
    builders[1]->replaceFirstTag("numSamples", std::to_string(numSamples));
  }

  builders[1]->replaceFirstTag("doMultiSample", std::to_string(doMultiSample));
  builders[1]->replaceFirstTag("maxAccumColors", std::to_string(maxAccumColors));

  _shader = rsrcMgr.createShader(builders);
  glContext->bindShader(_shader);

  // TODO(croot): automate the texture image unit binding
  auto lastUsedImgUnit = _shader->setSamplerArrayTextureImageUnit(
      "rgbaArraySampler", static_cast<gl::GLenum>(GL_TEXTURE0), numSamples);
  _shader->setSamplerTextureImageUnit("id1AArraySampler", lastUsedImgUnit + 1);
  _shader->setSamplerTextureImageUnit("id1BArraySampler", lastUsedImgUnit + 2);
  _shader->setSamplerTextureImageUnit("id2ArraySampler", lastUsedImgUnit + 3);

  size_t width = getWidth();
  size_t height = getHeight();
  size_t depth = queryRenderManager->getPerGpuData().size();
  if (depth == 0) {
    // the texture array needs to be initialized to something
    depth = 1;
  }
  GLTexture2dSampleProps sampleProps;

  _rgbaTextureArrays.resize(numSamples);
  _rgbaRsrcs.resize(numSamples, 0);

  for (size_t i = 0; i < numSamples; ++i) {
    _rgbaTextureArrays[i] = rsrcMgr.createTexture2dArray(
        ResourceTrackingString("EglQueryRenderCompositor RGBA", i),
        width,
        height,
        depth,
        PixelFormat::RGBA8,
        1,
        sampleProps);
    _rgbaRsrcs[i] = initCudaGraphicsResource(gpuId,
                                             _rgbaTextureArrays[i]->getId(),
                                             _rgbaTextureArrays[i]->getTarget(),
                                             CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
  }

  if (doHitTest()) {
    _id1ATextureArray = rsrcMgr.createTexture2dArray(
        ResourceTrackingString("EglQueryRenderCompositor ID1A"),
        width,
        height,
        depth,
        PixelFormat::R32UI,
        1,
        sampleProps);
    _id1ARsrc = initCudaGraphicsResource(gpuId,
                                         _id1ATextureArray->getId(),
                                         _id1ATextureArray->getTarget(),
                                         CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);

    _id1BTextureArray = rsrcMgr.createTexture2dArray(
        ResourceTrackingString("EglQueryRenderCompositor ID1B"),
        width,
        height,
        depth,
        PixelFormat::R32UI,
        1,
        sampleProps);
    _id1BRsrc = initCudaGraphicsResource(gpuId,
                                         _id1BTextureArray->getId(),
                                         _id1BTextureArray->getTarget(),
                                         CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);

    _id2TextureArray = rsrcMgr.createTexture2dArray(
        ResourceTrackingString("EglQueryRenderCompositor ID2"),
        width,
        height,
        depth,
        PixelFormat::R32I,
        1,
        sampleProps);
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
  auto& qrmPerGpuData = _renderManager->getPerGpuData();
  auto& cudaCtxVector = _cudaMgr->getDeviceContexts();
  for (auto& itr : _consumedRsrcs) {
    auto perGpuItem = qrmPerGpuData.find(itr.first);
    if (perGpuItem == qrmPerGpuData.end()) {
      // TODO(scb): Is this actually possible? If so we need to correct the
      // design so it isn't. As part of tearing down a device (or all devices)
      // any attached components need to be destroyed / disconnected first.
      CHECK(false) << "Could not shutdown compositor on gpu id: " << itr.first
                   << ". Device context was likely destroyed";
    }
    CHECK(perGpuItem != qrmPerGpuData.end())
        << itr.first << " " << qrmPerGpuData.size() << " "
        << (*qrmPerGpuData.begin())->getGpuId();
    DeviceContext::ContextGuard ctx_guard(&(*perGpuItem)->getDeviceContext(), false);
    auto gpuIdx = itr.first - _startGpuId;
    CudaStateGuard cudaStateGuard((*perGpuItem)->getDeviceContext(),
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

  DeviceContext::ContextGuard ctx_guard(&_deviceContext, false);

  auto& rsrcMgr = OpenGLContext::getGLFromDevice(_deviceContext)->getResourceManager();

  auto gpuId = _deviceContext.getGpuId();
  CudaStateGuard cudaStateGuard(this);
  if (_rgbaTextureArrays.size()) {
    CHECK_EQ(_rgbaTextureArrays.size(), _rgbaRsrcs.size());
    for (size_t i = 0; i < _rgbaTextureArrays.size(); ++i) {
      destroyCudaGraphicsResource(gpuId, _rgbaRsrcs[i]);
      rsrcMgr.destroyTexture2dArray(_rgbaTextureArrays[i]);
      _rgbaTextureArrays[i] = nullptr;
    }
  }

  if (_id1ATextureArray) {
    destroyCudaGraphicsResource(gpuId, _id1ARsrc);
    rsrcMgr.destroyTexture2dArray(_id1ATextureArray);
    _id1ATextureArray = nullptr;
  }

  if (_id1BTextureArray) {
    destroyCudaGraphicsResource(gpuId, _id1BRsrc);
    rsrcMgr.destroyTexture2dArray(_id1BTextureArray);
    _id1BTextureArray = nullptr;
  }

  if (_id2TextureArray) {
    destroyCudaGraphicsResource(gpuId, _id2Rsrc);
    rsrcMgr.destroyTexture2dArray(_id2TextureArray);
    _id2TextureArray = nullptr;
  }

  // TODO(croot): do depth

  if (_accumulationCpTextureArray) {
    destroyCudaGraphicsResource(gpuId, _accumulationCpRsrc);
    rsrcMgr.destroyTexture2dArray(_accumulationCpTextureArray);
    _accumulationCpTextureArray = nullptr;
  }

  if (_accumulationTextureArray) {
    rsrcMgr.destroyTexture2dArray(_accumulationTextureArray);
    _accumulationTextureArray = nullptr;
  }
#else
  DeviceContext::ContextGuard ctx_guard(&_deviceContext, false);
#endif
}

void EglQueryRenderCompositorImpl::_resizeImpl(size_t width, size_t height) {
#ifdef HAVE_CUDA
  auto gpuId = _deviceContext.getGpuId();

  DeviceContext::ContextGuard ctx_guard(&_deviceContext, true);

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

  if (!_rebuildCudaConsumedRsrcs) {
    const auto doMultiSample = (getNumSamples() > 1);
    auto& qrmPerGpuData = _renderManager->getPerGpuData();
    auto& cudaCtxVector = _cudaMgr->getDeviceContexts();
    for (auto& itr : _consumedRsrcs) {
      auto perGpuItem = qrmPerGpuData.find(itr.first);
      CHECK(perGpuItem != qrmPerGpuData.end());
      ctx_guard.activate(&(*perGpuItem)->getDeviceContext());

      auto gpuIdx = itr.first - _startGpuId;
      CudaStateGuard cudaStateGuard((*perGpuItem)->getDeviceContext(),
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
#endif
}

GLTexture2d* EglQueryRenderCompositorImpl::createFboTexture2d(
    const std::string& resourceTrackingString,
    const DeviceContext& deviceContext,
    FboAttachment texType) {
  size_t width = getWidth();
  size_t height = getHeight();
  size_t numSamples = getNumSamples();

  auto gpuId = deviceContext.getGpuId();
  auto& rsrcMgr = OpenGLContext::getGLFromDevice(deviceContext)->getResourceManager();
  GLTexture2d* tex = QueryFramebuffer::createFboTexture2d(
      resourceTrackingString, rsrcMgr, texType, width, height, numSamples);

  auto itr = _consumedRsrcs.find(gpuId);
  if (itr == _consumedRsrcs.end()) {
    auto rtn = _consumedRsrcs.emplace(
        std::piecewise_construct, std::forward_as_tuple(gpuId), std::forward_as_tuple());
    CHECK(rtn.second);
    itr = rtn.first;
  }

  switch (texType) {
    case FboAttachment::Color:
      itr->second.rgbaTextures.emplace(tex);
      break;
    case FboAttachment::ID1A:
      itr->second.id1ATextures.emplace(tex);
      break;
    case FboAttachment::ID1B:
      itr->second.id1BTextures.emplace(tex);
      break;
    case FboAttachment::ID2:
      itr->second.id2Textures.emplace(tex);
      break;
    default:
      CHECK(false);
  }

  _rebuildCudaConsumedRsrcs = true;

  return tex;
}

void EglQueryRenderCompositorImpl::_initAccumResources(size_t width,
                                                       size_t height,
                                                       size_t depth) {
#ifdef HAVE_CUDA
  DeviceContext::ContextGuard ctx_guard(nullptr, true);

  auto gpuId = _deviceContext.getGpuId();
  auto gpuIdx = gpuId - _startGpuId;
  auto& cudaCtxVector = _cudaMgr->getDeviceContexts();

  if (!_accumulationCpTextureArray) {
    ctx_guard.activate(&_deviceContext);
    CudaStateGuard cudaStateGuard(_deviceContext, cudaCtxVector[gpuIdx]);

    CHECK(!_accumulationTextureArray && !_accumulatorShader);

    auto& rsrcMgr = OpenGLContext::getGLFromDevice(_deviceContext)->getResourceManager();
    auto& shaderMgr = _renderManager->getShaderManager();

    _accumulationCpTextureArray = rsrcMgr.createTexture2dArray(
        ResourceTrackingString("EglQueryRenderCompositor AccumCp"),
        width,
        height,
        depth,
        PixelFormat::R32UI);
    _accumulationCpRsrc =
        initCudaGraphicsResource(gpuId,
                                 _accumulationCpTextureArray->getId(),
                                 _accumulationCpTextureArray->getTarget(),
                                 CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
    _accumulationTextureArray = rsrcMgr.createTexture2dArray(
        ResourceTrackingString("EglQueryRenderCompositor Accum"),
        width,
        height,
        depth,
        PixelFormat::R32UI);

    auto accum_builders = shaderMgr.createSharedBuilderVector(
        {{std::string("Rendering/fullScreenTriangle.vert"),
          GfxDriver::ShaderStage::kVertex},
         {std::string("Rendering/multiGpuCompositeAccumulator.frag"),
          GfxDriver::ShaderStage::kFragment}});

    _accumulatorShader = rsrcMgr.createShader(accum_builders);
  } else if (depth > _accumulationCpTextureArray->getDepth()) {
    ctx_guard.activate(&_deviceContext);
    CudaStateGuard cudaStateGuard(_deviceContext, cudaCtxVector[gpuIdx]);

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
        _accumulationCpTextureArray->getWidth() ==
            _accumulationTextureArray->getWidth() &&
        _accumulationCpTextureArray->getHeight() ==
            _accumulationTextureArray->getHeight() &&
        _accumulationCpTextureArray->getDepth() == _accumulationTextureArray->getDepth());

#endif
}

void EglQueryRenderCompositorImpl::_cleanupAccumResources() {
#ifdef HAVE_CUDA
  DeviceContext::ContextGuard ctx_guard(nullptr, true);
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
    ctx_guard.activate(&_deviceContext);

    auto gpuId = _deviceContext.getGpuId();
    auto gpuIdx = gpuId - _startGpuId;
    auto& cudaCtxVector = _cudaMgr->getDeviceContexts();
    CudaStateGuard cudaStateGuard(_deviceContext, cudaCtxVector[gpuIdx]);

    destroyCudaGraphicsResource(gpuId, _accumulationCpRsrc);
    _accumulationCpTextureArray = nullptr;

    _accumulationTextureArray = nullptr;
    _accumulatorShader = nullptr;
  } else {
    CHECK(_accumulationCpTextureArray && _accumulationTextureArray &&
          _accumulationCpTextureArray->getDepth() ==
              _accumulationTextureArray->getDepth())
        << "accumulation cp texture array size: "
        << (_accumulationCpTextureArray ? _accumulationTextureArray->getDepth() : 0)
        << ", final accumulation texture array size: "
        << (_accumulationTextureArray ? _accumulationTextureArray->getDepth() : 0);

    auto& cudaCtxVector = _cudaMgr->getDeviceContexts();
    if (maxSize != _accumulationCpTextureArray->getDepth()) {
      ctx_guard.activate(&_deviceContext);

      auto gpuId = _deviceContext.getGpuId();
      auto gpuIdx = gpuId - _startGpuId;
      CudaStateGuard cudaStateGuard(_deviceContext, cudaCtxVector[gpuIdx]);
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
#endif
}

void EglQueryRenderCompositorImpl::registerAccumulatorTexture(GLTexture2d* tex,
                                                              size_t accumIdx,
                                                              size_t numTexturesInArray) {
  // TODO(croot): make thread safe?

  CHECK(accumIdx < numTexturesInArray);

  _initAccumResources(getWidth(), getHeight(), numTexturesInArray);

  auto gpuId = tex->getDeviceContext().getGpuId();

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
    const ::GfxDriver::GL::GLTexture2d* tex,
    size_t accumIdx) {
  // TODO(croot): if the tex is not found at the accumIdx, should we indicate where it
  // can be found?

  // TODO(croot): make thread safe?

  auto gpuId = tex->getDeviceContext().getGpuId();
  auto itr = _consumedRsrcs.find(gpuId);
  CHECK(itr != _consumedRsrcs.end() && accumIdx < itr->second.accumTextures.size() &&
        itr->second.accumTextures[accumIdx].txPtr == tex);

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
    const DeviceContext& srcDeviceContext,
    QueryFramebuffer& framebuffer,
    const size_t width,
    const size_t height,
    const bool doHitTest,
    const bool doDepthTest,
    const int gpuCnt,
    ScaleAccumRender* accumRender,
    const int accumulatorCnt) {
#ifdef HAVE_CUDA
  // TODO(croot): do we need to do a flush/finish before copying?
  // or will the copy take care of that for us?

  // NOTE: the cuda context for the gpu this composite is going to run on
  // should've been made current already
  auto srcGpuId = srcDeviceContext.getGpuId();
  auto dstGpuId = _deviceContext.getGpuId();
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

  DeviceContext::ContextGuard ctx_guard(nullptr, false);
  if (accumRender) {
    CHECK(_accumulationCpTextureArray && _accumulationTextureArray);
    CHECK_EQ(_accumulationCpTextureArray->getDepth(),
             _accumulationTextureArray->getDepth());
    ctx_guard.activate(&_deviceContext);
    _rndrCudaStateGuard->mapCudaRsrc(_accumulationCpRsrc);

    ctx_guard.activate(&srcDeviceContext);
    auto& textures = accumRender->getTextureArrayRef(srcGpuId);
    CHECK(textures.size() <= _accumulationCpTextureArray->getDepth() &&
          textures.size() <= rsrcItr->second.accumTextures.size());

    localCudaStateGuard = std::make_unique<CudaStateGuard>(
        (*perGpuItem)->getDeviceContext(), cudaCtxVector[srcGpuIdx]);
    for (size_t i = 0; i < textures.size(); ++i) {
      auto txWidth = textures[i]->getWidth();
      auto txHeight = textures[i]->getHeight();
      CHECK(txWidth <= _accumulationCpTextureArray->getWidth() &&
            txHeight <= _accumulationCpTextureArray->getHeight() &&
            txWidth <= _accumulationTextureArray->getWidth() &&
            txHeight <= _accumulationTextureArray->getHeight() && width <= txWidth &&
            height <= txHeight);
      CHECK(rsrcItr->second.accumTextures[i].txPtr == textures[i]);

      // NOTE: we're initializing and destroying the cuda graphics resource
      // for the accumulation count textures as they can be routinely resized,
      // and they need to be unregistered during resizing.
      // We don't know coming in whether those textures are going to be resized,
      // so we need to remove that dependency.
      // TODO(croot): to avert this init/destroy loop here, we could create a
      // QueryTexture object, much like QueryBuffer, that handles the CUDA mapping
      // and remove that resource management from here.
      CHECK(!rsrcItr->second.accumTextures[i].txCudaRsrc) << i;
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
    ctx_guard.activate(&_deviceContext);
    _rndrCudaStateGuard->unmapCudaRsrc(_accumulationCpRsrc);

    // clear out the accumulation texture the first time
    if (accumulatorCnt == 0 && gpuCnt == 0) {
      _accumulationTextureArray->clear(PixelFormat::R32UI, nullptr);
    }

    // deactivate writing to the id/depth buffers - do that by disabling hit/depth
    // on the fbo before binding
    const auto currHitTest = _framebufferPtr->doHitTest();
    const auto currDepthTest = _framebufferPtr->doDepthTest();
    _framebufferPtr->setHitTest(false);
    _framebufferPtr->setDepthTest(false);
    _framebufferPtr->bind();
    auto glContext = OpenGLContext::getGLFromDevice(_deviceContext);
    glContext->bindShader(_accumulatorShader);
    _accumulatorShader->setSamplerTextureImageUnit("accumulatorSampler",
                                                   static_cast<gl::GLenum>(GL_TEXTURE0));
    _accumulatorShader->setSamplerAttribute("accumulatorSampler",
                                            _accumulationCpTextureArray);
    _accumulatorShader->setImageLoadStoreAttribute("inTxPixelCounter",
                                                   _accumulationTextureArray);
    _accumulatorShader->setUniformAttribute("numAccumTextures", textures.size());

    // NOTE: the blend equations should have been set in QueryRenderer
    glContext->enable(static_cast<gl::GLenum>(GL_BLEND));

    // no multisampling, so force-disable any sample shading
    const auto multisampleEnabled =
        glContext->getAttr<bool>(static_cast<gl::GLenum>(GL_MULTISAMPLE));
    glContext->disable(static_cast<gl::GLenum>(GL_MULTISAMPLE));

    glContext->setViewport(0, 0, width, height);

    glContext->drawFullscreenQuad();

    // TODO(croot): push/pop state
    glContext->setEnabled(static_cast<gl::GLenum>(GL_MULTISAMPLE), multisampleEnabled);

    // reset framebuffer hit/depth settings
    _framebufferPtr->setHitTest(currHitTest);
    _framebufferPtr->setDepthTest(currDepthTest);
  } else {
    ctx_guard.activate(&_deviceContext);
    for (size_t i = 0; i < numSamples; ++i) {
      _rndrCudaStateGuard->mapCudaRsrc(_rgbaRsrcs[i]);
    }

    ctx_guard.activate(&srcDeviceContext);
    localCudaStateGuard = std::make_unique<CudaStateGuard>(
        (*perGpuItem)->getDeviceContext(), cudaCtxVector[srcGpuIdx]);
    auto rgbaTex = framebuffer.getGLTexture2d(FboAttachment::Color);
    CHECK(rgbaTex);
    CHECK_EQ(rgbaTex->getNumSamples(), numSamples);

    if (numSamples == 1) {
      auto rgbaRsrc = rsrcItr->second.rgbaTextures.find(rgbaTex);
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
      auto glFramebuffer = framebuffer.getGLFramebuffer();
      smaaPass->runSeparateMSPass(
          width, height, OpenGLContext::getGLFromDevice(srcDeviceContext), glFramebuffer);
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
    ctx_guard.activate(&_deviceContext);
    _rndrCudaStateGuard->mapCudaRsrcs(rsrcs);

    ctx_guard.activate(&srcDeviceContext);
    if (!localCudaStateGuard) {
      localCudaStateGuard = std::make_unique<CudaStateGuard>(
          (*perGpuItem)->getDeviceContext(), cudaCtxVector[srcGpuIdx]);
    }

    GLTexture2d* id1ATex = nullptr;
    GLTexture2d* id1BTex = nullptr;
    GLTexture2d* id2Tex = nullptr;
    CUgraphicsResource id1ACudaRsrc, id1BCudaRsrc, id2CudaRsrc;
    if (numSamples > 1) {
      auto aaFbo = (*perGpuItem)->getAntiAliasingFramebuffer();
      framebuffer.blitToFramebuffer(*(aaFbo), 0, 0, width, height, false, true, false);
      id1ATex = aaFbo->getGLTexture2d(FboAttachment::ID1A);
      id1BTex = aaFbo->getGLTexture2d(FboAttachment::ID1B);
      id2Tex = aaFbo->getGLTexture2d(FboAttachment::ID2);
      CHECK(id1ATex && id2Tex);
      id1ACudaRsrc = rsrcItr->second.id1ABlitRsrc;
      if (id1BTex) {
        id1BCudaRsrc = rsrcItr->second.id1BBlitRsrc;
      }
      id2CudaRsrc = rsrcItr->second.id2BlitRsrc;
    } else {
      id1ATex = framebuffer.getGLTexture2d(FboAttachment::ID1A);
      id1BTex = framebuffer.getGLTexture2d(FboAttachment::ID1B);
      id2Tex = framebuffer.getGLTexture2d(FboAttachment::ID2);
      CHECK(id1ATex && id2Tex);

      auto id1ARsrc = rsrcItr->second.id1ATextures.find(id1ATex);
      CHECK(id1ARsrc != rsrcItr->second.id1ATextures.end());
      id1ACudaRsrc = id1ARsrc->txCudaRsrc;

      if (id1BTex) {
        auto id1BRsrc = rsrcItr->second.id1BTextures.find(id1BTex);
        CHECK(id1BRsrc != rsrcItr->second.id1BTextures.end());
        id1BCudaRsrc = id1BRsrc->txCudaRsrc;
      }
      auto id2Rsrc = rsrcItr->second.id2Textures.find(id2Tex);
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
    _perPassGpuOverrideCB(srcDeviceContext,
                          framebuffer,
                          width,
                          height,
                          doHitTest,
                          doDepthTest,
                          gpuCnt,
                          accumRender,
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
  DeviceContext::ContextGuard ctx_guard(&_deviceContext);
  _rndrCudaStateGuard->unmapAllCudaRsrcs();

  _framebufferPtr->setHitTest(accumulatorScalePtr ? false : doHitTest);

  // TODO(croot): when full depth testing is supported, make sure to
  // do setDepthTest(doDepthTest)
  _framebufferPtr->setDepthTest(false);
  _framebufferPtr->bind();
  auto glContext = OpenGLContext::getGLFromDevice(_deviceContext);
  glContext->setViewport(0, 0, width, height);
  if (passCnt == 0) {
    _deviceContext.setClearColor(0, 0, 0, 0);
    _deviceContext.clearAll();
  }

  if (accumulatorScalePtr && accumulatorScalePtr->getAccumRender()) {
    // NOTE: the blend equations should have been set in QueryRenderer
    glContext->enable(static_cast<gl::GLenum>(GL_BLEND));

    if (!_passCompleteOverrideCB) {
      accumulatorScalePtr->getAccumRender()->render(
          glContext, _deviceContext.getGpuId(), _accumulationTextureArray);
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
    _framebufferPtr->bind();
  }

  glContext->bindShader(_shader);

  // we're doing the blending manually in the shader, so disable any blending here
  // TODO(croot): but what about multiple passes? Is this going to work then?
  // I think this will be a bug!!!!
  // __deviceContextPtr->disable(GL_BLEND);

  // When multi-sampling, we want to read from all the samples too,
  // so enable sample shading to enforce that.
  glContext->enable(static_cast<gl::GLenum>(GL_MULTISAMPLE));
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

  _shader->setUniformAttribute(
      "functionSelector",
      (accumulatorScalePtr ? COMP_FUNC_ID_SELECTOR : COMP_FUNC_COLOR_SELECTOR));

  glContext->drawFullscreenQuad();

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
  const auto& ctx = queryRenderer->getContext();

  ScopeGuard compositeStateHolder = [this] {
    _perPassGpuOverrideCB = nullptr;
    _passCompleteOverrideCB = nullptr;
    _qrmPerGpuDataPtr = nullptr;
  };

  _qrmPerGpuDataPtr = &(ctx.getRootGpuCache().getRootPerGpuData());

  const auto doHitTest = ctx.doHitTest();
  // const auto doDepthTest = ctx.doDepthTest();
  const auto doMultiSample = getNumSamples() > 1;

  if (_rebuildCudaConsumedRsrcs) {
    auto& cudaCtxVector = _cudaMgr->getDeviceContexts();
    for (auto& itr : _consumedRsrcs) {
      auto perGpuItem = _qrmPerGpuDataPtr->find(itr.first);
      CHECK(perGpuItem != _qrmPerGpuDataPtr->end());
      DeviceContext::ContextGuard ctx_guard(&(*perGpuItem)->getDeviceContext());
      auto gpuIdx = itr.first - _startGpuId;
      CudaStateGuard cudaStateGuard((*perGpuItem)->getDeviceContext(),
                                    cudaCtxVector[gpuIdx]);

      if (doMultiSample) {
        auto smaaPass = (*perGpuItem)->getSMAAPassPtr();
        CHECK_EQ(smaaPass->getNumSamples(), getNumSamples());
        auto& msTextures = smaaPass->getSeparateMSTextures();
        CHECK_EQ(msTextures.size(), getNumSamples());
        itr.second.rgbaSamplesRsrcs.resize(msTextures.size(), 0);
        for (size_t i = 0; i < msTextures.size(); ++i) {
          CHECK(!itr.second.rgbaSamplesRsrcs[i]) << i;
          itr.second.rgbaSamplesRsrcs[i] =
              initCudaGraphicsResource(itr.first,
                                       msTextures[i]->getId(),
                                       msTextures[i]->getTarget(),
                                       CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY);
        }
        if (doHitTest) {
          auto aaFbo = (*perGpuItem)->getAntiAliasingFramebuffer();
          auto id1ATex = aaFbo->getGLTexture2d(FboAttachment::ID1A);
          if (id1ATex) {
            CHECK(!itr.second.id1ABlitRsrc);
            itr.second.id1ABlitRsrc =
                initCudaGraphicsResource(itr.first,
                                         id1ATex->getId(),
                                         id1ATex->getTarget(),
                                         CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY);
          }
          auto id1BTex = aaFbo->getGLTexture2d(FboAttachment::ID1B);
          if (id1BTex) {
            CHECK(!itr.second.id1BBlitRsrc);
            itr.second.id1BBlitRsrc =
                initCudaGraphicsResource(itr.first,
                                         id1BTex->getId(),
                                         id1BTex->getTarget(),
                                         CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY);
          }
          auto id2Tex = aaFbo->getGLTexture2d(FboAttachment::ID2);
          if (id2Tex) {
            CHECK(!itr.second.id2BlitRsrc);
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
          CHECK(rsrcItr->txPtr);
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
          CHECK(rsrcItr->txPtr);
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
          CHECK(rsrcItr->txPtr);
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
          CHECK(rsrcItr->txPtr);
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

  DeviceContext::ContextGuard ctx_guard(nullptr, false);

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
  auto gpuId = _deviceContext.getGpuId();
  CHECK(_rgbaTextureArrays.size() && numFbos);
  for (size_t i = 0; i < _rgbaTextureArrays.size(); ++i) {
    if (_rgbaTextureArrays[i]->getDepth() != numFbos) {
      ctx_guard.activate(&_deviceContext);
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
      ctx_guard.activate(&_deviceContext);
      destroyCudaGraphicsResource(gpuId, _id1ARsrc);
      _id1ATextureArray->resize(numFbos);
      _id1ARsrc = initCudaGraphicsResource(gpuId,
                                           _id1ATextureArray->getId(),
                                           _id1ATextureArray->getTarget(),
                                           CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
      CHECK(numFbos == _id1ATextureArray->getDepth());
    }

    if (_id1BTextureArray && _id1BTextureArray->getDepth() != numFbos) {
      ctx_guard.activate(&_deviceContext);
      destroyCudaGraphicsResource(gpuId, _id1BRsrc);
      _id1BTextureArray->resize(numFbos);
      _id1BRsrc = initCudaGraphicsResource(gpuId,
                                           _id1BTextureArray->getId(),
                                           _id1BTextureArray->getTarget(),
                                           CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
      CHECK(numFbos == _id1BTextureArray->getDepth());
    }

    if (_id2TextureArray->getDepth() != numFbos) {
      ctx_guard.activate(&_deviceContext);
      destroyCudaGraphicsResource(gpuId, _id2Rsrc);
      _id2TextureArray->resize(numFbos);
      _id2Rsrc = initCudaGraphicsResource(gpuId,
                                          _id2TextureArray->getId(),
                                          _id2TextureArray->getTarget(),
                                          CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
      CHECK(numFbos == _id2TextureArray->getDepth());
    }
  }

  // store the overide callbacks
  _perPassGpuOverrideCB = perPassGpuOverrideCB;
  _passCompleteOverrideCB = passCompleteOverrideCB;

  QueryRenderer::renderPasses(*_qrmPerGpuDataPtr,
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
