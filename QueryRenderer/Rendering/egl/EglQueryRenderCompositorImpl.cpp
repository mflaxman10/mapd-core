// TODO(scb): WELCOME TO INCLUDE DEPENDENCY HELL!
// These 2 rapidjson includes MUST be here or we get weird compile failures.
#include <rapidjson/document.h>
#include <rapidjson/writer.h>

#include "QueryRenderer/Rendering/egl/EglQueryRenderCompositorImpl.h"

#include <boost/algorithm/string/replace.hpp>

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/RenderError.h"
#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "GfxDriver/Types.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/QueryRenderer.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Rendering/QueryFramebuffer.h"
#include "QueryRenderer/Rendering/QueryRenderSMAAPass.h"
#include "QueryRenderer/ResourceTracking.h"
#include "QueryRenderer/Scales/ScaleAccumRender.h"
#include "QueryRenderer/Types.h"
#include "Shared/scope.h"

#ifdef HAVE_CUDA
#include "QueryRenderer/Utils/CudaUtils.h"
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
using ::GfxDriver::InterleavedBufferLayout;
using ::GfxDriver::InterleavedBufferLayoutShPtr;
using ::GfxDriver::OutOfGpuMemoryError;
using ::GfxDriver::PixelFormat;
using ::GfxDriver::ResourceManager;
using ::GfxDriver::ShaderManager;
using ::GfxDriver::Texture2d;
using ::GfxDriver::Texture2dArray;
using ::GfxDriver::TextureSamplerState;
using ::GfxDriver::GL::OpenGLContext;
using ::GfxDriver::GL::OpenGLContextShPtr;

#ifdef HAVE_CUDA
namespace {
static const std::string kErrAppendStr = "EGL compositing";

void copyTextureToTextureArray(
    EglQueryRenderCompositorImpl::CudaStateGuard& cuda_state_guard,
    const CUcontext& src_cuda_ctx,
    const GpuId src_gpu_id,
    CUgraphicsResource& src_texture_resource,
    const CUcontext& dst_cuda_ctx,
    const GpuId dst_gpu_id,
    CUgraphicsResource& dst_texture_array_resource,
    const size_t dst_texture_array_index,
    const size_t width,
    const size_t height,
    const size_t num_elem_bytes,
    const bool do_async = true) {
  CUarray dst_texture_ptr;
  CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
      cuGraphicsSubResourceGetMappedArray(
          &dst_texture_ptr, dst_texture_array_resource, dst_texture_array_index, 0),
      dst_gpu_id,
      kErrAppendStr);

  CUarray src_texture_ptr;
  cuda_state_guard.mapCudaResource(src_texture_resource);
  CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
      cuGraphicsSubResourceGetMappedArray(&src_texture_ptr, src_texture_resource, 0, 0),
      src_gpu_id,
      kErrAppendStr);

  // TODO(croot):
  // Using cuArrayGetDescriptor(), should I verify that the width/height
  // and element/pixel type are correct?

  CUDA_MEMCPY3D_PEER copy_params;
  copy_params.Depth = 1;
  copy_params.Height = height;
  copy_params.WidthInBytes = width * num_elem_bytes;
  copy_params.dstArray = dst_texture_ptr;
  copy_params.dstContext = dst_cuda_ctx;
  copy_params.dstDevice = 0;
  copy_params.dstHeight = height;
  copy_params.dstHost = 0;
  copy_params.dstLOD = 0;
  copy_params.dstMemoryType = CU_MEMORYTYPE_ARRAY;
  copy_params.dstPitch = 0;
  copy_params.dstXInBytes = 0;
  copy_params.dstY = 0;
  copy_params.dstZ = 0;
  copy_params.srcArray = src_texture_ptr;
  copy_params.srcContext = src_cuda_ctx;
  copy_params.srcDevice = 0;
  copy_params.srcHeight = height;
  copy_params.srcHost = 0;
  copy_params.srcLOD = 0;
  copy_params.srcMemoryType = CU_MEMORYTYPE_ARRAY;
  copy_params.srcPitch = 0;
  copy_params.srcXInBytes = 0;
  copy_params.srcY = 0;
  copy_params.srcZ = 0;

  if (do_async) {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuMemcpy3DPeerAsync(&copy_params, 0), src_gpu_id, kErrAppendStr);
  } else {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuMemcpy3DPeer(&copy_params), src_gpu_id, kErrAppendStr);
  }
}

CUgraphicsResource initCudaGraphicsResource(
    const GpuId gpu_id,
    const GLuint gl_texture_id,
    const gl::GLenum gl_target,
    unsigned int usage_flags = CU_GRAPHICS_REGISTER_FLAGS_NONE) {
  CUdevice cuda_device;

  CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&cuda_device), gpu_id);

  RUNTIME_EX_ASSERT(cuda_device == static_cast<int>(gpu_id),
                    "Invalid cuda context when registering a texture for egl "
                    "compositing. GL resource gpu id: " +
                        std::to_string(gpu_id) + " does not match cuda device id: " +
                        std::to_string(cuda_device) + ".");

  CUgraphicsResource resource;
  auto result = cuGraphicsGLRegisterImage(
      &resource, gl_texture_id, static_cast<GLenum>(gl_target), usage_flags);

  if (result == CUDA_ERROR_UNKNOWN || result == CUDA_ERROR_NOT_SUPPORTED) {
    throw OutOfGpuMemoryError(
        "Cuda error code=" + std::to_string(result) +
        ", CUDA_ERROR_UNKNOWN/CUDA_ERROR_NOT_SUPPORTED, possibly not enough gpu memory "
        "available on gpu " +
        std::to_string(gpu_id) + " for the requested texture id " +
        std::to_string(gl_texture_id) + ".");
  }

  CHECK_RENDER_CUDA_ERRORS_MEMCHECK(result, gpu_id, kErrAppendStr);

  return resource;
}

void destroyCudaGraphicsResource(const GpuId gpu_id, CUgraphicsResource& cuda_resource) {
  CUdevice cuda_device;

  if (cuda_resource) {
    auto result = cuCtxGetDevice(&cuda_device);
    if (result != CUDA_ERROR_DEINITIALIZED && result != CUDA_ERROR_NOT_INITIALIZED) {
      CHECK_RENDER_CUDA_ERRORS(result, gpu_id);

      RUNTIME_EX_ASSERT(cuda_device == static_cast<int>(gpu_id),
                        "Invalid cuda context when unregistering a texture used for egl "
                        "compositing. GL resource gpu id: " +
                            std::to_string(gpu_id) + " does not match cuda device id: " +
                            std::to_string(cuda_device) + ".");

      CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
          cuGraphicsUnregisterResource(cuda_resource), gpu_id, kErrAppendStr);
    }
    cuda_resource = 0;
  }
}
}  // namespace
#endif

EglQueryRenderCompositorImpl::CudaStateGuard::CudaStateGuard(
    EglQueryRenderCompositorImpl* curr_compositor)
    : device_ctx(curr_compositor->getDeviceContext()) {
#ifdef HAVE_CUDA
  const auto gpu_id = device_ctx.getGpuId();
  auto gpu_index = gpu_id - curr_compositor->start_gpu_id_;
  auto& cuda_ctx_vector = curr_compositor->cuda_mgr_->getDeviceContexts();
  cuda_ctx = cuda_ctx_vector[gpu_index];
  CHECK_RENDER_CUDA_ERRORS(cuCtxPushCurrent(cuda_ctx), gpu_id);
#endif
}

EglQueryRenderCompositorImpl::CudaStateGuard::CudaStateGuard(
    const DeviceContext& device_ctx,
    const CUcontext& cuda_ctx)
    : device_ctx(device_ctx), cuda_ctx(cuda_ctx) {
#ifdef HAVE_CUDA
  CHECK_RENDER_CUDA_ERRORS(cuCtxPushCurrent(cuda_ctx), device_ctx.getGpuId());
#endif
}

EglQueryRenderCompositorImpl::CudaStateGuard::~CudaStateGuard() {
#ifdef HAVE_CUDA
  if (mapped_cuda_resources.size()) {
    DeviceContext::ContextGuard ctx_guard(&device_ctx, true);

    unmapAllCudaResources();
  }
  CHECK_RENDER_CUDA_ERRORS(cuCtxPopCurrent(0), device_ctx.getGpuId());
#endif
}

void EglQueryRenderCompositorImpl::CudaStateGuard::mapCudaResource(
    CUgraphicsResource& cuda_resource) {
#ifdef HAVE_CUDA
  if (mapped_cuda_resources.find(cuda_resource) == mapped_cuda_resources.end()) {
    std::unique_ptr<CudaStateGuard>
        new_guard;  // used if we need to reset the cuda context
    CUdevice curr_dev;
    const auto gpu_id = device_ctx.getGpuId();
    CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&curr_dev), gpu_id);
    if (curr_dev != static_cast<int>(gpu_id)) {
      new_guard = std::make_unique<CudaStateGuard>(device_ctx, cuda_ctx);
    }

    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsMapResources(1, &cuda_resource, 0), gpu_id, kErrAppendStr);
    mapped_cuda_resources.insert(cuda_resource);
  }
#endif
}

void EglQueryRenderCompositorImpl::CudaStateGuard::mapCudaResources(
    std::vector<CUgraphicsResource>& cuda_resources) {
#ifdef HAVE_CUDA
  if (cuda_resources.size()) {
    std::unique_ptr<CudaStateGuard>
        new_guard;  // used if we need to reset the cuda context
    CUdevice curr_dev;
    const auto gpu_id = device_ctx.getGpuId();
    CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&curr_dev), gpu_id);
    if (curr_dev != static_cast<int>(gpu_id)) {
      new_guard = std::make_unique<CudaStateGuard>(device_ctx, cuda_ctx);
    }

    for (auto& cuda_resource : cuda_resources) {
      if (mapped_cuda_resources.find(cuda_resource) == mapped_cuda_resources.end()) {
        CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
            cuGraphicsMapResources(1, &cuda_resource, 0), gpu_id, kErrAppendStr);
        mapped_cuda_resources.insert(cuda_resource);
      }
    }
  }
#endif
}

void EglQueryRenderCompositorImpl::CudaStateGuard::unmapCudaResource(
    CUgraphicsResource& cuda_resource) {
#ifdef HAVE_CUDA
  auto itr = mapped_cuda_resources.find(cuda_resource);
  if (itr != mapped_cuda_resources.end()) {
    std::unique_ptr<CudaStateGuard>
        new_guard;  // used if we need to reset the cuda context
    CUdevice curr_dev;
    const auto gpu_id = device_ctx.getGpuId();
    CHECK_RENDER_CUDA_ERRORS(cuCtxGetDevice(&curr_dev), gpu_id);
    if (curr_dev != static_cast<int>(gpu_id)) {
      new_guard = std::make_unique<CudaStateGuard>(device_ctx, cuda_ctx);
    }

    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsUnmapResources(1, &cuda_resource, 0), gpu_id, kErrAppendStr);
    mapped_cuda_resources.erase(itr);
  }
#endif
}

void EglQueryRenderCompositorImpl::CudaStateGuard::unmapAllCudaResources() {
#ifdef HAVE_CUDA
  const auto gpu_id = device_ctx.getGpuId();
  for (auto resource : mapped_cuda_resources) {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsUnmapResources(1, &resource, 0), gpu_id, kErrAppendStr);
  }
  mapped_cuda_resources.clear();
#endif
}

const int EglQueryRenderCompositorImpl::max_accum_colors = static_cast<int>(
    ScaleAccumRender::convertNumTexturesToNumVals(ScaleAccumRender::maxTextures,
                                                  AccumulatorType::kBlend));

EglQueryRenderCompositorImpl::EglQueryRenderCompositorImpl(
    const GlobalRenderContext& global_context,
    const CudaMgr_Namespace::CudaMgr* cuda_mgr,
    const DeviceContext& device_ctx,
    const size_t num_samples,
    const bool do_hit_test,
    const bool do_depth_test,
    const bool do_stencil)
    : QueryRenderCompositorImpl(global_context,
                                cuda_mgr,
                                device_ctx,
                                num_samples,
                                do_hit_test,
                                do_depth_test,
                                do_stencil)
    , start_gpu_id_(global_context.getStartGpuId())
#ifdef HAVE_CUDA
    , cuda_mgr_(cuda_mgr)
#else
    , cuda_mgr_(nullptr)
#endif
    , device_ctx_(device_ctx)
    , id1A_texture_array_(nullptr)
    , id1A_resource_(0)
    , id1B_texture_array_(nullptr)
    , id1B_resource_(0)
    , id2_texture_array_(nullptr)
    , id2_resource_(0)
    , accumulation_texture_array_(nullptr)
    , accumulation_copy_texture_array_(nullptr)
    , accumulation_copy_resource_(0)
    , rebuild_cuda_consumed_resources_(false) {
#ifdef HAVE_CUDA
  initResources();
#endif
}

void EglQueryRenderCompositorImpl::initResources() {
#ifdef HAVE_CUDA
  auto gpu_id = device_ctx_.getGpuId();
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, false);
  auto& resource_mgr = device_ctx_.getResourceManager();
  auto& shader_mgr = global_context_.getShaderManager();

  std::string frag_src;

  const auto num_samples = getNumSamples();
  bool do_multisample = (num_samples > 1);

  std::string frag_template = do_multisample ? "Rendering/egl/eglMultiGpuComposite.frag"
                                             : "Rendering/multiGpuComposite.frag";

  auto builders = shader_mgr.createBuilderVector(
      {{"Rendering/fullScreenTriangle.vert"}, frag_template});

  if (do_multisample) {
    builders[1]->replaceFirstTag("numSamples", std::to_string(num_samples));
  }

  builders[1]->replaceFirstTag("doMultiSample", std::to_string(do_multisample));
  builders[1]->replaceFirstTag("maxAccumColors", std::to_string(max_accum_colors));

  compositor_material_ = resource_mgr.createMaterial("EGL Comp", builders);

  size_t width = getWidth();
  size_t height = getHeight();
  size_t depth = global_context_.getRootPerGpuData().size();
  if (depth == 0) {
    // the texture array needs to be initialized to something
    depth = 1;
  }

  rgba_texture_arrays_.resize(num_samples);
  rgba_resources_.resize(num_samples, 0);

  for (size_t i = 0; i < num_samples; ++i) {
    rgba_texture_arrays_[i] = resource_mgr.createTexture2dArray(
        ResourceTrackingString("EglQueryRenderCompositor RGBA", i),
        width,
        height,
        depth,
        PixelFormat::kRGBA8,
        1);
    rgba_resources_[i] = initCudaGraphicsResource(
        gpu_id,
        rgba_texture_arrays_[i]->getResourceHandle(),
        static_cast<GfxDriver::GL::GLTexture2dArray*>(rgba_texture_arrays_[i].get())
            ->getTarget(),
        CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
  }

  if (doHitTest()) {
    id1A_texture_array_ = resource_mgr.createTexture2dArray(
        ResourceTrackingString("EglQueryRenderCompositor ID1A"),
        width,
        height,
        depth,
        PixelFormat::kR32UI,
        1);
    id1A_resource_ = initCudaGraphicsResource(
        gpu_id,
        id1A_texture_array_->getResourceHandle(),
        static_cast<GfxDriver::GL::GLTexture2dArray*>(id1A_texture_array_.get())
            ->getTarget(),
        CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);

    id1B_texture_array_ = resource_mgr.createTexture2dArray(
        ResourceTrackingString("EglQueryRenderCompositor ID1B"),
        width,
        height,
        depth,
        PixelFormat::kR32UI,
        1);
    id1B_resource_ = initCudaGraphicsResource(
        gpu_id,
        id1B_texture_array_->getResourceHandle(),
        static_cast<GfxDriver::GL::GLTexture2dArray*>(id1B_texture_array_.get())
            ->getTarget(),
        CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);

    id2_texture_array_ = resource_mgr.createTexture2dArray(
        ResourceTrackingString("EglQueryRenderCompositor ID2"),
        width,
        height,
        depth,
        PixelFormat::kR32I,
        1);
    id2_resource_ = initCudaGraphicsResource(
        gpu_id,
        id2_texture_array_->getResourceHandle(),
        static_cast<GfxDriver::GL::GLTexture2dArray*>(id2_texture_array_.get())
            ->getTarget(),
        CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
  }
#endif
}

EglQueryRenderCompositorImpl::~EglQueryRenderCompositorImpl() {
  // need to make the renderer active to properly delete the GL resources
  // TODO(croot): reset to previously active renderer?

#ifdef HAVE_CUDA
  const auto do_multisample = (getNumSamples() > 1);
  auto& qrm_per_gpu_data = global_context_.getRootPerGpuData();
  auto& cuda_ctx_vector = cuda_mgr_->getDeviceContexts();
  for (auto& itr : consumed_resources_) {
    auto perGpuItem = qrm_per_gpu_data.find(itr.first);
    if (perGpuItem == qrm_per_gpu_data.end()) {
      // TODO(scb): Is this actually possible? If so we need to correct the
      // design so it isn't. As part of tearing down a device (or all devices)
      // any attached components need to be destroyed / disconnected first.
      CHECK(false) << "Could not shutdown compositor on gpu id: " << itr.first
                   << ". Device context was likely destroyed";
    }
    CHECK(perGpuItem != qrm_per_gpu_data.end())
        << itr.first << " " << qrm_per_gpu_data.size() << " "
        << (*qrm_per_gpu_data.begin())->getGpuId();
    DeviceContext::ContextGuard ctx_guard(&(*perGpuItem)->getDeviceContext(), false);
    auto gpu_index = itr.first - start_gpu_id_;
    CudaStateGuard cudaStateGuard((*perGpuItem)->getDeviceContext(),
                                  cuda_ctx_vector[gpu_index]);

    if (do_multisample) {
      for (auto& resource : itr.second.rgba_samples_resources) {
        destroyCudaGraphicsResource(itr.first, resource);
      }
      if (itr.second.id1A_blit_resource) {
        destroyCudaGraphicsResource(itr.first, itr.second.id1A_blit_resource);
      }
      if (itr.second.id1B_blit_resource) {
        destroyCudaGraphicsResource(itr.first, itr.second.id1B_blit_resource);
      }
      if (itr.second.id2_blit_resource) {
        destroyCudaGraphicsResource(itr.first, itr.second.id2_blit_resource);
      }
    } else {
      CUgraphicsResource tmp;
      for (auto& resource : itr.second.rgba_textures) {
        tmp = resource.texture_cuda_resource;
        destroyCudaGraphicsResource(itr.first, tmp);
      }

      for (auto& resource : itr.second.id1A_textures) {
        tmp = resource.texture_cuda_resource;
        destroyCudaGraphicsResource(itr.first, tmp);
      }

      for (auto& resource : itr.second.id1B_textures) {
        tmp = resource.texture_cuda_resource;
        destroyCudaGraphicsResource(itr.first, tmp);
      }

      for (auto& resource : itr.second.id2_textures) {
        tmp = resource.texture_cuda_resource;
        destroyCudaGraphicsResource(itr.first, tmp);
      }

      // TODO(croot): handle depth
    }
  }

  DeviceContext::ContextGuard ctx_guard(&device_ctx_, false);

  auto& resource_mgr = OpenGLContext::getGLFromDevice(device_ctx_)->getResourceManager();

  auto gpu_id = device_ctx_.getGpuId();
  CudaStateGuard cudaStateGuard(this);
  if (rgba_texture_arrays_.size()) {
    CHECK_EQ(rgba_texture_arrays_.size(), rgba_resources_.size());
    for (size_t i = 0; i < rgba_texture_arrays_.size(); ++i) {
      destroyCudaGraphicsResource(gpu_id, rgba_resources_[i]);
      resource_mgr.destroyTexture2dArray(std::move(rgba_texture_arrays_[i]));
    }
  }

  if (id1A_texture_array_) {
    destroyCudaGraphicsResource(gpu_id, id1A_resource_);
    resource_mgr.destroyTexture2dArray(std::move(id1A_texture_array_));
  }

  if (id1B_texture_array_) {
    destroyCudaGraphicsResource(gpu_id, id1B_resource_);
    resource_mgr.destroyTexture2dArray(std::move(id1B_texture_array_));
  }

  if (id2_texture_array_) {
    destroyCudaGraphicsResource(gpu_id, id2_resource_);
    resource_mgr.destroyTexture2dArray(std::move(id2_texture_array_));
  }

  // TODO(croot): do depth

  if (accumulation_copy_texture_array_) {
    destroyCudaGraphicsResource(gpu_id, accumulation_copy_resource_);
    resource_mgr.destroyTexture2dArray(std::move(accumulation_copy_texture_array_));
  }

  if (accumulation_texture_array_) {
    resource_mgr.destroyTexture2dArray(std::move(accumulation_texture_array_));
  }
#else
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, false);
#endif
}

void EglQueryRenderCompositorImpl::resizeImpl(size_t width, size_t height) {
#ifdef HAVE_CUDA
  auto gpu_id = device_ctx_.getGpuId();

  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);

  CudaStateGuard cudaStateGuard(this);
  if (rgba_texture_arrays_.size()) {
    CHECK_EQ(rgba_texture_arrays_.size(), rgba_resources_.size());
    for (size_t i = 0; i < rgba_texture_arrays_.size(); ++i) {
      destroyCudaGraphicsResource(gpu_id, rgba_resources_[i]);
      rgba_texture_arrays_[i]->resize(width, height);
      rgba_resources_[i] = initCudaGraphicsResource(
          gpu_id,
          rgba_texture_arrays_[i]->getResourceHandle(),
          static_cast<GfxDriver::GL::GLTexture2dArray*>(rgba_texture_arrays_[i].get())
              ->getTarget(),
          CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
    }
  }

  if (id1A_texture_array_) {
    CHECK(doHitTest());
    destroyCudaGraphicsResource(gpu_id, id1A_resource_);
    id1A_texture_array_->resize(width, height);
    id1A_resource_ = initCudaGraphicsResource(
        gpu_id,
        id1A_texture_array_->getResourceHandle(),
        static_cast<GfxDriver::GL::GLTexture2dArray*>(id1A_texture_array_.get())
            ->getTarget(),
        CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
  }

  if (id1B_texture_array_) {
    CHECK(doHitTest());
    destroyCudaGraphicsResource(gpu_id, id1B_resource_);
    id1B_texture_array_->resize(width, height);
    id1B_resource_ = initCudaGraphicsResource(
        gpu_id,
        id1B_texture_array_->getResourceHandle(),
        static_cast<GfxDriver::GL::GLTexture2dArray*>(id1B_texture_array_.get())
            ->getTarget(),
        CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
  }

  if (id2_texture_array_) {
    CHECK(doHitTest());
    destroyCudaGraphicsResource(gpu_id, id2_resource_);
    id2_texture_array_->resize(width, height);
    id2_resource_ = initCudaGraphicsResource(
        gpu_id,
        id2_texture_array_->getResourceHandle(),
        static_cast<GfxDriver::GL::GLTexture2dArray*>(id2_texture_array_.get())
            ->getTarget(),
        CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
  }

  // TODO(croot): do depth

  if (accumulation_copy_texture_array_) {
    destroyCudaGraphicsResource(gpu_id, accumulation_copy_resource_);
    accumulation_copy_texture_array_->resize(width, height);
    accumulation_copy_resource_ =
        initCudaGraphicsResource(gpu_id,
                                 accumulation_copy_texture_array_->getResourceHandle(),
                                 static_cast<GfxDriver::GL::GLTexture2dArray*>(
                                     accumulation_copy_texture_array_.get())
                                     ->getTarget(),
                                 CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
  }

  if (accumulation_texture_array_) {
    accumulation_texture_array_->resize(width, height);
  }

  if (!rebuild_cuda_consumed_resources_) {
    const auto do_multisample = (getNumSamples() > 1);
    auto& qrm_per_gpu_data = global_context_.getRootPerGpuData();
    auto& cuda_ctx_vector = cuda_mgr_->getDeviceContexts();
    for (auto& itr : consumed_resources_) {
      auto per_gpu_item = qrm_per_gpu_data.find(itr.first);
      CHECK(per_gpu_item != qrm_per_gpu_data.end());
      ctx_guard.activate(&(*per_gpu_item)->getDeviceContext());

      auto gpu_index = itr.first - start_gpu_id_;
      CudaStateGuard cudaStateGuard((*per_gpu_item)->getDeviceContext(),
                                    cuda_ctx_vector[gpu_index]);

      if (do_multisample) {
        for (auto& resource : itr.second.rgba_samples_resources) {
          destroyCudaGraphicsResource(itr.first, resource);
        }
        if (itr.second.id1A_blit_resource) {
          destroyCudaGraphicsResource(itr.first, itr.second.id1A_blit_resource);
        }
        if (itr.second.id1B_blit_resource) {
          destroyCudaGraphicsResource(itr.first, itr.second.id1B_blit_resource);
        }
        if (itr.second.id2_blit_resource) {
          destroyCudaGraphicsResource(itr.first, itr.second.id2_blit_resource);
        }
      } else {
        CUgraphicsResource tmp;
        for (auto& resource : itr.second.rgba_textures) {
          tmp = resource.texture_cuda_resource;
          destroyCudaGraphicsResource(itr.first, tmp);
        }

        for (auto& resource : itr.second.id1A_textures) {
          tmp = resource.texture_cuda_resource;
          destroyCudaGraphicsResource(itr.first, tmp);
        }

        for (auto& resource : itr.second.id1B_textures) {
          tmp = resource.texture_cuda_resource;
          destroyCudaGraphicsResource(itr.first, tmp);
        }

        for (auto& resource : itr.second.id2_textures) {
          tmp = resource.texture_cuda_resource;
          destroyCudaGraphicsResource(itr.first, tmp);
        }

        // TODO(croot): handle depth
      }
    }
    rebuild_cuda_consumed_resources_ = true;
  }
#endif
}

GfxDriver::resource_ptr<Texture2d> EglQueryRenderCompositorImpl::createFboTexture2d(
    const std::string& resource_tracking_string,
    const DeviceContext& device_ctx,
    FboAttachment texture_type) {
  size_t width = getWidth();
  size_t height = getHeight();
  size_t num_samples = getNumSamples();

  auto gpu_id = device_ctx.getGpuId();
  auto& resource_mgr = OpenGLContext::getGLFromDevice(device_ctx)->getResourceManager();
  auto texture = QueryFramebuffer::createFboTexture2d(
      resource_tracking_string, resource_mgr, texture_type, width, height, num_samples);

  auto itr = consumed_resources_.try_emplace(gpu_id).first;
  CHECK(itr != consumed_resources_.end());

  switch (texture_type) {
    case FboAttachment::Color:
      itr->second.rgba_textures.emplace(texture.get());
      break;
    case FboAttachment::ID1A:
      itr->second.id1A_textures.emplace(texture.get());
      break;
    case FboAttachment::ID1B:
      itr->second.id1B_textures.emplace(texture.get());
      break;
    case FboAttachment::ID2:
      itr->second.id2_textures.emplace(texture.get());
      break;
    default:
      CHECK(false);
  }

  rebuild_cuda_consumed_resources_ = true;

  return texture;
}

void EglQueryRenderCompositorImpl::initAccumResources(size_t width,
                                                      size_t height,
                                                      size_t depth) {
#ifdef HAVE_CUDA
  DeviceContext::ContextGuard ctx_guard(nullptr, true);

  auto gpu_id = device_ctx_.getGpuId();
  auto gpu_index = gpu_id - start_gpu_id_;
  auto& cuda_ctx_vector = cuda_mgr_->getDeviceContexts();

  if (!accumulation_copy_texture_array_) {
    ctx_guard.activate(&device_ctx_);
    CudaStateGuard cuda_state_guard(device_ctx_, cuda_ctx_vector[gpu_index]);

    CHECK(!accumulation_texture_array_ && !accumulator_material_);

    auto& resource_mgr =
        OpenGLContext::getGLFromDevice(device_ctx_)->getResourceManager();

    accumulation_copy_texture_array_ = resource_mgr.createTexture2dArray(
        ResourceTrackingString("EglQueryRenderCompositor AccumCp"),
        width,
        height,
        depth,
        PixelFormat::kR32UI);
    accumulation_copy_resource_ =
        initCudaGraphicsResource(gpu_id,
                                 accumulation_copy_texture_array_->getResourceHandle(),
                                 static_cast<GfxDriver::GL::GLTexture2dArray*>(
                                     accumulation_copy_texture_array_.get())
                                     ->getTarget(),
                                 CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
    accumulation_texture_array_ = resource_mgr.createTexture2dArray(
        ResourceTrackingString("EglQueryRenderCompositor Accum"),
        width,
        height,
        depth,
        PixelFormat::kR32UI);

    auto accum_builders = global_context_.getShaderManager().createBuilderVector(
        {{"Rendering/fullScreenTriangle.vert"},
         {"Rendering/multiGpuCompositeAccumulator.frag"}});

    accumulator_material_ = resource_mgr.createMaterial("EGL Comp Accum", accum_builders);
  } else if (depth > accumulation_copy_texture_array_->getDepth()) {
    ctx_guard.activate(&device_ctx_);
    CudaStateGuard cudaStateGuard(device_ctx_, cuda_ctx_vector[gpu_index]);

    destroyCudaGraphicsResource(gpu_id, accumulation_copy_resource_);
    accumulation_copy_texture_array_->resize(depth);
    accumulation_copy_resource_ =
        initCudaGraphicsResource(gpu_id,
                                 accumulation_copy_texture_array_->getResourceHandle(),
                                 static_cast<GfxDriver::GL::GLTexture2dArray*>(
                                     accumulation_copy_texture_array_.get())
                                     ->getTarget(),
                                 CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);

    accumulation_texture_array_->resize(depth);
  }

  CHECK(accumulation_copy_texture_array_ && accumulation_texture_array_ &&
        accumulator_material_ &&
        accumulation_copy_texture_array_->getWidth() ==
            accumulation_texture_array_->getWidth() &&
        accumulation_copy_texture_array_->getHeight() ==
            accumulation_texture_array_->getHeight() &&
        accumulation_copy_texture_array_->getDepth() ==
            accumulation_texture_array_->getDepth());
#endif
}

void EglQueryRenderCompositorImpl::cleanupAccumResources() {
#ifdef HAVE_CUDA
  DeviceContext::ContextGuard ctx_guard(nullptr, true);
  // TODO(croot): should we cleanup any expired weak ptrs?
  size_t max_size = 0;
  for (auto& itr : consumed_resources_) {
    for (int i = static_cast<int>(itr.second.accum_textures.size()) - 1;
         i >= static_cast<int>(max_size);
         --i) {
      if (!itr.second.accum_textures[i].isEmpty() && i >= static_cast<int>(max_size)) {
        max_size = i + 1;
        break;
      }
    }
  }

  if (max_size == 0) {
    ctx_guard.activate(&device_ctx_);

    auto gpu_id = device_ctx_.getGpuId();
    auto gpu_index = gpu_id - start_gpu_id_;
    auto& cuda_ctx_vector = cuda_mgr_->getDeviceContexts();
    CudaStateGuard cudaStateGuard(device_ctx_, cuda_ctx_vector[gpu_index]);

    destroyCudaGraphicsResource(gpu_id, accumulation_copy_resource_);
    accumulation_copy_texture_array_ = nullptr;

    accumulation_texture_array_ = nullptr;
    accumulator_material_ = nullptr;
  } else {
    CHECK(accumulation_copy_texture_array_ && accumulation_texture_array_ &&
          accumulation_copy_texture_array_->getDepth() ==
              accumulation_texture_array_->getDepth())
        << "accumulation cp texture array size: "
        << (accumulation_copy_texture_array_
                ? accumulation_copy_texture_array_->getDepth()
                : 0)
        << ", final accumulation texture array size: "
        << (accumulation_texture_array_ ? accumulation_texture_array_->getDepth() : 0);

    auto& cuda_ctx_vector = cuda_mgr_->getDeviceContexts();
    if (max_size != accumulation_copy_texture_array_->getDepth()) {
      ctx_guard.activate(&device_ctx_);

      auto gpuId = device_ctx_.getGpuId();
      auto gpuIdx = gpuId - start_gpu_id_;
      CudaStateGuard cudaStateGuard(device_ctx_, cuda_ctx_vector[gpuIdx]);
      destroyCudaGraphicsResource(gpuId, accumulation_copy_resource_);
      accumulation_copy_texture_array_->resize(max_size);
      accumulation_copy_resource_ =
          initCudaGraphicsResource(gpuId,
                                   accumulation_copy_texture_array_->getResourceHandle(),
                                   static_cast<GfxDriver::GL::GLTexture2dArray*>(
                                       accumulation_copy_texture_array_.get())
                                       ->getTarget(),
                                   CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);

      accumulation_texture_array_->resize(max_size);
    }
  }
#endif
}

void EglQueryRenderCompositorImpl::registerAccumulatorTexture(
    Texture2d* tex,
    size_t accumulator_index,
    size_t num_textures_in_array) {
  // TODO(croot): make thread safe?

  CHECK(accumulator_index < num_textures_in_array);

  initAccumResources(getWidth(), getHeight(), num_textures_in_array);

  auto gpuId = tex->getDeviceContext().getGpuId();

  auto itr = consumed_resources_.try_emplace(gpuId).first;
  CHECK(itr != consumed_resources_.end());

  for (auto& curritr : consumed_resources_) {
    if (num_textures_in_array > curritr.second.accum_textures.size()) {
      curritr.second.accum_textures.resize(num_textures_in_array);
    }
  }

  // TODO(croot): should we be careful and check to see if the tex has already been added?
  itr->second.accum_textures[accumulator_index].set(tex);
}

void EglQueryRenderCompositorImpl::unregisterAccumulatorTexture(
    const Texture2d* texture,
    size_t accumulator_index) {
  // TODO(croot): if the tex is not found at the accumIdx, should we indicate where it
  // can be found?

  // TODO(croot): make thread safe?

  auto gpu_id = texture->getDeviceContext().getGpuId();
  auto itr = consumed_resources_.find(gpu_id);
  CHECK(itr != consumed_resources_.end() &&
        accumulator_index < itr->second.accum_textures.size() &&
        itr->second.accum_textures[accumulator_index].texture == texture);

  itr->second.accum_textures[accumulator_index].empty();
  cleanupAccumResources();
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

void EglQueryRenderCompositorImpl::postPassPerGpuCB(const DeviceContext& src_device_ctx,
                                                    QueryFramebuffer& framebuffer,
                                                    const size_t width,
                                                    const size_t height,
                                                    const bool do_hit_test,
                                                    const bool do_depth_test,
                                                    const int gpu_count,
                                                    ScaleAccumRender* accum_render,
                                                    const int accumulator_count) {
#ifdef HAVE_CUDA
  // TODO(croot): do we need to do a flush/finish before copying?
  // or will the copy take care of that for us?

  // NOTE: the cuda context for the gpu this composite is going to run on
  // should've been made current already
  auto src_gpu_id = src_device_ctx.getGpuId();
  auto dst_gpu_id = device_ctx_.getGpuId();
  auto src_gpu_index = src_gpu_id - start_gpu_id_;
  auto dst_gpu_index = dst_gpu_id - start_gpu_id_;

  auto resource_itr = consumed_resources_.find(src_gpu_id);
  CHECK(resource_itr != consumed_resources_.end());

  const auto num_samples = getNumSamples();

  CHECK(qrm_per_gpu_data_);
  auto per_gpu_item = qrm_per_gpu_data_->find(src_gpu_id);
  CHECK(per_gpu_item != qrm_per_gpu_data_->end());

  auto& cuda_ctx_vector = cuda_mgr_->getDeviceContexts();
  std::unique_ptr<CudaStateGuard> local_cuda_state_guard;

  DeviceContext::ContextGuard ctx_guard(nullptr, false);
  if (accum_render) {
    CHECK(accumulation_copy_texture_array_ && accumulation_texture_array_);
    CHECK_EQ(accumulation_copy_texture_array_->getDepth(),
             accumulation_texture_array_->getDepth());
    ctx_guard.activate(&device_ctx_);
    rndr_cuda_state_guard_->mapCudaResource(accumulation_copy_resource_);

    ctx_guard.activate(&src_device_ctx);
    auto& textures = accum_render->getTextureArrayRef(src_gpu_id);
    CHECK(textures.size() <= accumulation_copy_texture_array_->getDepth() &&
          textures.size() <= resource_itr->second.accum_textures.size());

    local_cuda_state_guard = std::make_unique<CudaStateGuard>(
        (*per_gpu_item)->getDeviceContext(), cuda_ctx_vector[src_gpu_index]);
    for (size_t i = 0; i < textures.size(); ++i) {
      auto tx_width = textures[i]->getWidth();
      auto tx_height = textures[i]->getHeight();
      CHECK(tx_width <= accumulation_copy_texture_array_->getWidth() &&
            tx_height <= accumulation_copy_texture_array_->getHeight() &&
            tx_width <= accumulation_texture_array_->getWidth() &&
            tx_height <= accumulation_texture_array_->getHeight() && width <= tx_width &&
            height <= tx_height);
      CHECK(resource_itr->second.accum_textures[i].texture == textures[i]);

      // NOTE: we're initializing and destroying the cuda graphics resource
      // for the accumulation count textures as they can be routinely resized,
      // and they need to be unregistered during resizing.
      // We don't know coming in whether those textures are going to be resized,
      // so we need to remove that dependency.
      // TODO(croot): to avert this init/destroy loop here, we could create a
      // QueryTexture object, much like QueryBuffer, that handles the CUDA mapping
      // and remove that resource management from here.
      CHECK(!resource_itr->second.accum_textures[i].texture_cuda_resource) << i;
      resource_itr->second.accum_textures[i].texture_cuda_resource =
          initCudaGraphicsResource(
              src_gpu_id,
              textures[i]->getResourceHandle(),
              static_cast<GfxDriver::GL::GLTexture2d*>(textures[i])->getTarget(),
              CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY);

      copyTextureToTextureArray(
          *local_cuda_state_guard,
          cuda_ctx_vector[src_gpu_index],
          src_gpu_id,
          resource_itr->second.accum_textures[i].texture_cuda_resource,
          cuda_ctx_vector[dst_gpu_index],
          dst_gpu_id,
          accumulation_copy_resource_,
          i,
          width,
          height,
          sizeof(unsigned int),
          false);

      local_cuda_state_guard->unmapCudaResource(
          resource_itr->second.accum_textures[i].texture_cuda_resource);
      destroyCudaGraphicsResource(
          src_gpu_id, resource_itr->second.accum_textures[i].texture_cuda_resource);
    }
    local_cuda_state_guard = nullptr;

    // TODO(croot): this extra pass here could be a bottleneck.
    // Decided to do it this way because otherwise we'd have to create
    // a texture array for each accumulator texture per gpu, which
    // could be a memory hog depending on how many gpus and how
    // many accumulator textures.resourceItr
    ctx_guard.activate(&device_ctx_);
    rndr_cuda_state_guard_->unmapCudaResource(accumulation_copy_resource_);

    // clear out the accumulation texture the first time
    if (accumulator_count == 0 && gpu_count == 0) {
      accumulation_texture_array_->clear(PixelFormat::kR32UI, nullptr);
    }

    auto gl_context = OpenGLContext::getGLFromDevice(device_ctx_);

    // deactivate writing to the id/depth buffers - do that by disabling hit/depth
    // on the fbo before binding
    const auto curr_hit_test = framebuffer_->doHitTest();
    const auto curr_depth_test = framebuffer_->doDepthTest();
    const auto multisample_enabled =
        gl_context->getAttr<bool>(static_cast<gl::GLenum>(GL_MULTISAMPLE));
    const auto blend_enabled =
        gl_context->getAttr<bool>(static_cast<gl::GLenum>(GL_BLEND));

    ScopeGuard const unbind_and_disable = [&] {
      gl_context->bindMaterial(nullptr);
      gl_context->setEnabled(static_cast<gl::GLenum>(GL_MULTISAMPLE),
                             multisample_enabled);
      gl_context->setEnabled(static_cast<gl::GLenum>(GL_BLEND), blend_enabled);
      framebuffer_->setHitTest(curr_hit_test);
      framebuffer_->setDepthTest(curr_depth_test);
    };

    gl_context->bindMaterial(accumulator_material_.get());
    gl_context->enable(static_cast<gl::GLenum>(GL_BLEND));
    gl_context->disable(static_cast<gl::GLenum>(GL_MULTISAMPLE));

    framebuffer_->setHitTest(false);
    framebuffer_->setDepthTest(false);

    framebuffer_->bind();

    accumulator_material_->setSamplerAttribute("accumulatorSampler",
                                               *accumulation_copy_texture_array_);
    accumulator_material_->setImageLoadStoreAttribute("inTxPixelCounter",
                                                      *accumulation_texture_array_);
    accumulator_material_->setUniformAttribute("numAccumTextures",
                                               static_cast<int32_t>(textures.size()));

    gl_context->setViewport(0, 0, width, height);

    gl_context->drawFullscreenQuad();

  } else {
    ctx_guard.activate(&device_ctx_);
    for (size_t i = 0; i < num_samples; ++i) {
      rndr_cuda_state_guard_->mapCudaResource(rgba_resources_[i]);
    }

    ctx_guard.activate(&src_device_ctx);
    local_cuda_state_guard = std::make_unique<CudaStateGuard>(
        (*per_gpu_item)->getDeviceContext(), cuda_ctx_vector[src_gpu_index]);
    auto rgba_tex = framebuffer.getTexture2d(FboAttachment::Color);
    CHECK(rgba_tex);
    CHECK_EQ(rgba_tex->getNumSamples(), num_samples);

    if (num_samples == 1) {
      auto rgba_resource = resource_itr->second.rgba_textures.find(rgba_tex);
      CHECK(rgba_resource != resource_itr->second.rgba_textures.end());
      auto rgba_cuda_resource = rgba_resource->texture_cuda_resource;

      copyTextureToTextureArray(*local_cuda_state_guard,
                                cuda_ctx_vector[src_gpu_index],
                                src_gpu_id,
                                rgba_cuda_resource,
                                cuda_ctx_vector[dst_gpu_index],
                                dst_gpu_id,
                                rgba_resources_[0],
                                gpu_count,
                                width,
                                height,
                                4);
    } else {
      auto smaa_pass = (*per_gpu_item)->getSMAAPassPtr();
      auto gl_framebuffer = framebuffer.getFramebuffer();
      smaa_pass->runSeparateMultisamplePass(
          width, height, src_device_ctx, gl_framebuffer);
      for (size_t i = 0; i < resource_itr->second.rgba_samples_resources.size(); ++i) {
        copyTextureToTextureArray(*local_cuda_state_guard,
                                  cuda_ctx_vector[src_gpu_index],
                                  src_gpu_id,
                                  resource_itr->second.rgba_samples_resources[i],
                                  cuda_ctx_vector[dst_gpu_index],
                                  dst_gpu_id,
                                  rgba_resources_[i],
                                  gpu_count,
                                  width,
                                  height,
                                  4);
      }
    }
  }

  if (do_hit_test) {
    std::vector<CUgraphicsResource> resources = {id1A_resource_, id2_resource_};
    if (id1B_resource_) {
      resources.push_back(id1B_resource_);
    }
    ctx_guard.activate(&device_ctx_);
    rndr_cuda_state_guard_->mapCudaResources(resources);

    ctx_guard.activate(&src_device_ctx);
    if (!local_cuda_state_guard) {
      local_cuda_state_guard = std::make_unique<CudaStateGuard>(
          (*per_gpu_item)->getDeviceContext(), cuda_ctx_vector[src_gpu_index]);
    }

    Texture2d* id1A_tex = nullptr;
    Texture2d* id1B_tex = nullptr;
    Texture2d* id2_tex = nullptr;
    CUgraphicsResource id1A_cuda_resource, id1B_cuda_resource, id2_cuda_resource;
    if (num_samples > 1) {
      auto aaFbo = (*per_gpu_item)->getAntiAliasingFramebuffer();
      framebuffer.copyToFramebuffer(*(aaFbo), 0, 0, width, height, false, true, false);
      id1A_tex = aaFbo->getTexture2d(FboAttachment::ID1A);
      id1B_tex = aaFbo->getTexture2d(FboAttachment::ID1B);
      id2_tex = aaFbo->getTexture2d(FboAttachment::ID2);
      CHECK(id1A_tex && id2_tex);
      id1A_cuda_resource = resource_itr->second.id1A_blit_resource;
      if (id1B_tex) {
        id1B_cuda_resource = resource_itr->second.id1B_blit_resource;
      }
      id2_cuda_resource = resource_itr->second.id2_blit_resource;
    } else {
      id1A_tex = framebuffer.getTexture2d(FboAttachment::ID1A);
      id1B_tex = framebuffer.getTexture2d(FboAttachment::ID1B);
      id2_tex = framebuffer.getTexture2d(FboAttachment::ID2);
      CHECK(id1A_tex && id2_tex);

      auto id1A_resource = resource_itr->second.id1A_textures.find(id1A_tex);
      CHECK(id1A_resource != resource_itr->second.id1A_textures.end());
      id1A_cuda_resource = id1A_resource->texture_cuda_resource;

      if (id1B_tex) {
        auto id1B_resource = resource_itr->second.id1B_textures.find(id1B_tex);
        CHECK(id1B_resource != resource_itr->second.id1B_textures.end());
        id1B_cuda_resource = id1B_resource->texture_cuda_resource;
      }
      auto id2_resource = resource_itr->second.id2_textures.find(id2_tex);
      CHECK(id2_resource != resource_itr->second.id2_textures.end());
      id2_cuda_resource = id2_resource->texture_cuda_resource;
    }

    copyTextureToTextureArray(*local_cuda_state_guard,
                              cuda_ctx_vector[src_gpu_index],
                              src_gpu_id,
                              id1A_cuda_resource,
                              cuda_ctx_vector[dst_gpu_index],
                              dst_gpu_id,
                              id1A_resource_,
                              gpu_count,
                              width,
                              height,
                              sizeof(unsigned int));

    if (id1B_tex) {
      copyTextureToTextureArray(*local_cuda_state_guard,
                                cuda_ctx_vector[src_gpu_index],
                                src_gpu_id,
                                id1B_cuda_resource,
                                cuda_ctx_vector[dst_gpu_index],
                                dst_gpu_id,
                                id1B_resource_,
                                gpu_count,
                                width,
                                height,
                                sizeof(unsigned int));
    }

    copyTextureToTextureArray(*local_cuda_state_guard,
                              cuda_ctx_vector[src_gpu_index],
                              src_gpu_id,
                              id2_cuda_resource,
                              cuda_ctx_vector[dst_gpu_index],
                              dst_gpu_id,
                              id2_resource_,
                              gpu_count,
                              width,
                              height,
                              sizeof(int));
  }

  if (per_pass_gpu_override_cb_) {
    per_pass_gpu_override_cb_(src_device_ctx,
                              framebuffer,
                              width,
                              height,
                              do_hit_test,
                              do_depth_test,
                              gpu_count,
                              accum_render,
                              accumulator_count);
  }

#else
  CHECK(false) << "Cuda is not enabled. It is required as EGL-based compositing relies "
                  "on CUDA to do cross-gpu copy "
                  "of texture memory";
#endif
}

void EglQueryRenderCompositorImpl::compositePass(const std::set<GpuId>& render_used_gpus,
                                                 const std::set<GpuId>& pass_used_gpus,
                                                 const size_t width,
                                                 const size_t height,
                                                 const bool do_hit_test,
                                                 const bool do_depth_test,
                                                 const int pass_count,
                                                 ScaleAccumRender* accum_renderer) {
#ifdef HAVE_CUDA
  DeviceContext::ContextGuard ctx_guard(&device_ctx_);
  rndr_cuda_state_guard_->unmapAllCudaResources();

  // no hit testing with accumulation
  framebuffer_->setHitTest(accum_renderer ? false : do_hit_test);

  // TODO(croot): when full depth testing is supported, make sure to
  // do setDepthTest(doDepthTest)
  framebuffer_->setDepthTest(false);
  framebuffer_->bind();
  auto gl_context = OpenGLContext::getGLFromDevice(device_ctx_);
  gl_context->setViewport(0, 0, width, height);
  if (pass_count == 0) {
    device_ctx_.clearAttachmentsToZero();
  }

  if (accum_renderer) {
    // NOTE: the blend equations should have been set in QueryRenderer
    gl_context->enable(static_cast<gl::GLenum>(GL_BLEND));
    if (!pass_complete_override_cb_) {
      accum_renderer->render(
          device_ctx_, *framebuffer_, accumulation_texture_array_.get());
    }

    if (!do_hit_test) {
      // can just return at this point
      // TODO(croot): this may need to change at some point if
      // other things need to be rendered with an accumulation
      // Depth? Alternate rendering styles (i.e. stroking?)
      if (pass_complete_override_cb_) {
        pass_complete_override_cb_(render_used_gpus,
                                   pass_used_gpus,
                                   width,
                                   height,
                                   do_hit_test,
                                   do_depth_test,
                                   pass_count,
                                   accum_renderer);
      }
      return;
    }

    framebuffer_->setHitTest(do_hit_test);
    // TODO(croot): when full depth testing is supported, make sure to
    // do setDepthTest(doDepthTest)
    framebuffer_->setDepthTest(false);
    framebuffer_->bind();
  }

  gl_context->bindMaterial(compositor_material_.get());

  // we're doing the blending manually in the shader, so disable any blending here
  // TODO(croot): but what about multiple passes? Is this going to work then?
  // I think this will be a bug!!!!
  // __deviceContextPtr->disable(GL_BLEND);

  // When multi-sampling, we want to read from all the samples too,
  // so enable sample shading to enforce that.
  gl_context->enable(static_cast<gl::GLenum>(GL_MULTISAMPLE));
  compositor_material_->setSamplerArrayAttribute("rgbaArraySampler",
                                                 rgba_texture_arrays_);
  compositor_material_->setUniformAttribute("rgbaArraySize",
                                            static_cast<int32_t>(pass_used_gpus.size()));

  if (do_hit_test) {
    CHECK(id1A_texture_array_->getDepth() == id2_texture_array_->getDepth());
    compositor_material_->setSamplerAttribute("id1AArraySampler", *id1A_texture_array_);
    if (id1B_texture_array_) {
      CHECK(id1A_texture_array_->getDepth() == id1B_texture_array_->getDepth());
      compositor_material_->setSamplerAttribute("id1BArraySampler", *id1B_texture_array_);
    }
    compositor_material_->setSamplerAttribute("id2ArraySampler", *id2_texture_array_);
    compositor_material_->setUniformAttribute(
        "idArraySize", static_cast<int32_t>(pass_used_gpus.size()));
    compositor_material_->setUniformAttribute(
        "idBArraySize",
        (id1B_texture_array_ ? static_cast<int32_t>(pass_used_gpus.size())
                             : static_cast<int32_t>(0)));
  } else {
    compositor_material_->setUniformAttribute("idArraySize", static_cast<int32_t>(0));
  }

  compositor_material_->setUniformAttribute("passIdx", static_cast<int32_t>(pass_count));

  compositor_material_->setUniformAttribute(
      "functionSelector",
      (accum_renderer ? COMP_FUNC_ID_SELECTOR : COMP_FUNC_COLOR_SELECTOR));

  gl_context->drawFullscreenQuad();

  gl_context->bindMaterial(nullptr);

  if (pass_complete_override_cb_) {
    pass_complete_override_cb_(render_used_gpus,
                               pass_used_gpus,
                               width,
                               height,
                               do_hit_test,
                               do_depth_test,
                               pass_count,
                               accum_renderer);
  }
#endif
}

void EglQueryRenderCompositorImpl::render(const QueryRendererContext& ctx,
                                          const std::set<GpuId>& used_gpus,
                                          PerPassGpuCBFunc per_pass_gpu_override_cb,
                                          PassCompleteCBFunc pass_complete_override_cb) {
#ifdef HAVE_CUDA
  ScopeGuard compositeStateHolder = [this] {
    per_pass_gpu_override_cb_ = nullptr;
    pass_complete_override_cb_ = nullptr;
    qrm_per_gpu_data_ = nullptr;
  };

  qrm_per_gpu_data_ = &global_context_.getRootPerGpuData();

  const auto do_hit_test = ctx.doHitTest();
  // const auto doDepthTest = ctx.doDepthTest();
  const auto do_multisample = getNumSamples() > 1;

  if (rebuild_cuda_consumed_resources_) {
    auto& cuda_ctx_vector = cuda_mgr_->getDeviceContexts();
    for (auto& itr : consumed_resources_) {
      auto per_gpu_item = qrm_per_gpu_data_->find(itr.first);
      CHECK(per_gpu_item != qrm_per_gpu_data_->end());
      DeviceContext::ContextGuard ctx_guard(&(*per_gpu_item)->getDeviceContext());
      auto gpuIdx = itr.first - start_gpu_id_;
      CudaStateGuard cudaStateGuard((*per_gpu_item)->getDeviceContext(),
                                    cuda_ctx_vector[gpuIdx]);

      if (do_multisample) {
        auto smaa_pass = (*per_gpu_item)->getSMAAPassPtr();
        CHECK_EQ(smaa_pass->getNumSamples(), getNumSamples());
        auto& ms_textures = smaa_pass->getSeparateMultisampleTextures();
        CHECK_EQ(ms_textures.size(), getNumSamples());
        itr.second.rgba_samples_resources.resize(ms_textures.size(), 0);
        for (size_t i = 0; i < ms_textures.size(); ++i) {
          CHECK(!itr.second.rgba_samples_resources[i]) << i;
          itr.second.rgba_samples_resources[i] = initCudaGraphicsResource(
              itr.first,
              ms_textures[i]->getResourceHandle(),
              static_cast<GfxDriver::GL::GLTexture2d*>(ms_textures[i].get())->getTarget(),
              CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY);
        }
        if (do_hit_test) {
          auto aa_fbo = (*per_gpu_item)->getAntiAliasingFramebuffer();
          auto id1A_tex = aa_fbo->getTexture2d(FboAttachment::ID1A);
          if (id1A_tex) {
            CHECK(!itr.second.id1A_blit_resource);
            itr.second.id1A_blit_resource = initCudaGraphicsResource(
                itr.first,
                id1A_tex->getResourceHandle(),
                static_cast<GfxDriver::GL::GLTexture2d*>(id1A_tex)->getTarget(),
                CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY);
          }
          auto id1B_tex = aa_fbo->getTexture2d(FboAttachment::ID1B);
          if (id1B_tex) {
            CHECK(!itr.second.id1B_blit_resource);
            itr.second.id1B_blit_resource = initCudaGraphicsResource(
                itr.first,
                id1B_tex->getResourceHandle(),
                static_cast<GfxDriver::GL::GLTexture2d*>(id1B_tex)->getTarget(),
                CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY);
          }
          auto id2_tex = aa_fbo->getTexture2d(FboAttachment::ID2);
          if (id2_tex) {
            CHECK(!itr.second.id2_blit_resource);
            itr.second.id2_blit_resource = initCudaGraphicsResource(
                itr.first,
                id2_tex->getResourceHandle(),
                static_cast<GfxDriver::GL::GLTexture2d*>(id2_tex)->getTarget(),
                CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY);
          }
        }
      } else {
        for (auto resource_itr = itr.second.rgba_textures.begin();
             resource_itr != itr.second.rgba_textures.end();
             resource_itr++) {
          CHECK(resource_itr->texture);
          itr.second.rgba_textures.modify(
              resource_itr,
              UpdateCudaResource(initCudaGraphicsResource(
                  itr.first,
                  resource_itr->texture->getResourceHandle(),
                  static_cast<GfxDriver::GL::GLTexture2d*>(resource_itr->texture)
                      ->getTarget(),
                  CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY)));
        }

        for (auto resource_itr = itr.second.id1A_textures.begin();
             resource_itr != itr.second.id1A_textures.end();
             resource_itr++) {
          CHECK(resource_itr->texture);
          itr.second.id1A_textures.modify(
              resource_itr,
              UpdateCudaResource(initCudaGraphicsResource(
                  itr.first,
                  resource_itr->texture->getResourceHandle(),
                  static_cast<GfxDriver::GL::GLTexture2d*>(resource_itr->texture)
                      ->getTarget(),
                  CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY)));
        }

        for (auto resource_itr = itr.second.id1B_textures.begin();
             resource_itr != itr.second.id1B_textures.end();
             resource_itr++) {
          CHECK(resource_itr->texture);
          itr.second.id1B_textures.modify(
              resource_itr,
              UpdateCudaResource(initCudaGraphicsResource(
                  itr.first,
                  resource_itr->texture->getResourceHandle(),
                  static_cast<GfxDriver::GL::GLTexture2d*>(resource_itr->texture)
                      ->getTarget(),
                  CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY)));
        }

        for (auto resource_itr = itr.second.id2_textures.begin();
             resource_itr != itr.second.id2_textures.end();
             resource_itr++) {
          CHECK(resource_itr->texture);
          itr.second.id2_textures.modify(
              resource_itr,
              UpdateCudaResource(initCudaGraphicsResource(
                  itr.first,
                  resource_itr->texture->getResourceHandle(),
                  static_cast<GfxDriver::GL::GLTexture2d*>(resource_itr->texture)
                      ->getTarget(),
                  CU_GRAPHICS_REGISTER_FLAGS_READ_ONLY)));
        }
      }
      // TODO(croot): handle depth
    }
    rebuild_cuda_consumed_resources_ = false;
  }

  CudaStateGuard cuda_ctx_guard(this);
  rndr_cuda_state_guard_ = &cuda_ctx_guard;

  DeviceContext::ContextGuard ctx_guard(nullptr, false);

  size_t num_fbos = 0;
  for (auto& itr : consumed_resources_) {
    auto rgba_sz = itr.second.rgba_textures.size();
    num_fbos += rgba_sz;
    if (do_hit_test) {
      CHECK(itr.second.id1A_textures.size() == rgba_sz);
      if (id1B_texture_array_) {
        CHECK(itr.second.id1B_textures.size() == rgba_sz);
      }
      CHECK(itr.second.id2_textures.size() == rgba_sz);
    }
  }
  auto gpu_id = device_ctx_.getGpuId();
  CHECK(rgba_texture_arrays_.size() && num_fbos);
  for (size_t i = 0; i < rgba_texture_arrays_.size(); ++i) {
    if (rgba_texture_arrays_[i]->getDepth() != num_fbos) {
      ctx_guard.activate(&device_ctx_);
      destroyCudaGraphicsResource(gpu_id, rgba_resources_[i]);
      rgba_texture_arrays_[i]->resize(num_fbos);
      rgba_resources_[i] = initCudaGraphicsResource(
          gpu_id,
          rgba_texture_arrays_[i]->getResourceHandle(),
          static_cast<GfxDriver::GL::GLTexture2dArray*>(rgba_texture_arrays_[i].get())
              ->getTarget(),
          CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
      CHECK(num_fbos == rgba_texture_arrays_[i]->getDepth());
    }
  }

  if (do_hit_test) {
    CHECK(id1A_texture_array_ && id2_texture_array_);
    if (id1A_texture_array_->getDepth() != num_fbos) {
      ctx_guard.activate(&device_ctx_);
      destroyCudaGraphicsResource(gpu_id, id1A_resource_);
      id1A_texture_array_->resize(num_fbos);
      id1A_resource_ = initCudaGraphicsResource(
          gpu_id,
          id1A_texture_array_->getResourceHandle(),
          static_cast<GfxDriver::GL::GLTexture2dArray*>(id1A_texture_array_.get())
              ->getTarget(),
          CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
      CHECK(num_fbos == id1A_texture_array_->getDepth());
    }

    if (id1B_texture_array_ && id1B_texture_array_->getDepth() != num_fbos) {
      ctx_guard.activate(&device_ctx_);
      destroyCudaGraphicsResource(gpu_id, id1B_resource_);
      id1B_texture_array_->resize(num_fbos);
      id1B_resource_ = initCudaGraphicsResource(
          gpu_id,
          id1B_texture_array_->getResourceHandle(),
          static_cast<GfxDriver::GL::GLTexture2dArray*>(id1B_texture_array_.get())
              ->getTarget(),
          CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
      CHECK(num_fbos == id1B_texture_array_->getDepth());
    }

    if (id2_texture_array_->getDepth() != num_fbos) {
      ctx_guard.activate(&device_ctx_);
      destroyCudaGraphicsResource(gpu_id, id2_resource_);
      id2_texture_array_->resize(num_fbos);
      id2_resource_ = initCudaGraphicsResource(
          gpu_id,
          id2_texture_array_->getResourceHandle(),
          static_cast<GfxDriver::GL::GLTexture2dArray*>(id2_texture_array_.get())
              ->getTarget(),
          CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD);
      CHECK(num_fbos == id2_texture_array_->getDepth());
    }
  }

  // store the overide callbacks
  per_pass_gpu_override_cb_ = per_pass_gpu_override_cb;
  pass_complete_override_cb_ = pass_complete_override_cb;

  auto per_pass_gpu_cb = [this](auto&&... args) {
    postPassPerGpuCB(std::forward<decltype(args)>(args)...);
  };

  auto pass_complete_cb = [this](auto&&... args) {
    compositePass(std::forward<decltype(args)>(args)...);
  };

  global_context_.getRenderer().renderPasses(
      ctx, used_gpus, per_pass_gpu_cb, pass_complete_cb);
#endif
}

}  // namespace EGL
}  // namespace Impl
}  // namespace QueryRenderer
