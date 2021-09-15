#include "QueryRenderer/Rendering/GL/GLTextureTransferContext.h"

#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxInterop/Utils/CudaErrorCheck.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/Rendering/GL/GLTransferContextCudaUtils.h"
#include "QueryRenderer/Rendering/SeparateMultiSamplesPass.h"
#include "Shared/scope.h"

#include <cudaGL.h>  // do not reorder as this will break glbinding includes

#define PROFILE_TRANSFER 0
#if PROFILE_TRANSFER
#include <iomanip>
#include <iostream>
#include "Shared/measure.h"
#endif

using namespace gl;

namespace QueryRenderer {

GLTextureTransferContext::GLTextureTransferContext(
    const GlobalRenderContext& global_ctx,
    const CudaMgr_Namespace::CudaMgr* cuda_mgr,
    const gfx::DeviceContext& device_ctx,
    std::string_view name)
    : TextureTransferContext(name)
    , global_ctx_{global_ctx}
    , cuda_mgr_{cuda_mgr}
    , start_gpu_id_{static_cast<GpuId>(cuda_mgr->getStartGpu())}
    , dest_device_ctx_{device_ctx}
    , dest_gpu_id_{device_ctx.getGpuId()}
    , dest_cuda_ctx_{nullptr}
    , width_{0}
    , height_{0}
    , element_size_{0} {
  dest_cuda_ctx_ =
      cuda_mgr_->getDeviceContexts().at(dest_device_ctx_.getGpuId() - start_gpu_id_);
}

GLTextureTransferContext::~GLTextureTransferContext() {
  destroyResources();
}

void GLTextureTransferContext::setDestinationTextureArrays(
    std::vector<gfx::Texture*>&& texture_arrays) {
  dest_texture_arrays_ = std::move(texture_arrays);
  CHECK_GT(dest_texture_arrays_.size(), size_t(0));

  // Get size in bytes of each pixel and verify all textures have the same size
  element_size_ = gfx::pixelFormatDataSize(dest_texture_arrays_[0]->getPixelFormat());
  for (auto const* texture : dest_texture_arrays_) {
    CHECK_EQ(gfx::pixelFormatDataSize(texture->getPixelFormat()), element_size_);
  }
}

void GLTextureTransferContext::buildResources(uint32_t width, uint32_t height) {
  width_ = width;
  height_ = height;

  destroyResources();

  // Destination / target resources
  gfx::DeviceContext::ContextGuard ctx_guard(&dest_device_ctx_, true);
  CudaGLStateGuard cuda_state_guard(dest_device_ctx_, dest_cuda_ctx_);
  auto num_textures = dest_texture_arrays_.size();
  if (num_textures) {
    dest_cuda_resources_.resize(num_textures);
    for (size_t i = 0; i < num_textures; ++i) {
      dest_cuda_resources_[i] =
          init_cuda_graphics_resource(dest_gpu_id_, dest_texture_arrays_[i]);
    }
  }

  // Source resources
  for (auto& gpu_data_itr : source_gpu_data_) {
    auto& gpu_data = gpu_data_itr.second;
    ctx_guard.activate(&gpu_data.device_ctx);
    CudaGLStateGuard cuda_state_guard(gpu_data.device_ctx, gpu_data.cuda_ctx);
    auto num_textures = gpu_data.textures.size();
    gpu_data.cuda_resources.resize(num_textures);
    for (size_t i = 0; i < num_textures; ++i) {
      gpu_data.cuda_resources[i] =
          init_cuda_graphics_resource(gpu_data.gpu_id, gpu_data.textures[i]);
    }
  }
}

void GLTextureTransferContext::destroyResources() {
  // Destination / target resources
  gfx::DeviceContext::ContextGuard ctx_guard(&dest_device_ctx_, true);
  CudaGLStateGuard cuda_state_guard(dest_device_ctx_, dest_cuda_ctx_);
  for (auto cuda_resource : dest_cuda_resources_) {
    destroy_cuda_graphics_resources(dest_gpu_id_, cuda_resource);
  }
  dest_cuda_resources_.clear();

  // Source resources
  for (auto& gpu_data_itr : source_gpu_data_) {
    auto& gpu_data = gpu_data_itr.second;
    ctx_guard.activate(&gpu_data.device_ctx);
    CudaGLStateGuard cuda_state_guard(gpu_data.device_ctx, gpu_data.cuda_ctx);
    for (auto cuda_resource : gpu_data.cuda_resources) {
      destroy_cuda_graphics_resources(gpu_data.gpu_id, cuda_resource);
    }
    gpu_data.cuda_resources.clear();
  }
}

void GLTextureTransferContext::registerSourceDevice(
    const RootPerGpuData& gpu_data,
    std::vector<const gfx::Texture*>&& textures,
    uint32_t dest_texture_array_index) {
  auto const& device_ctx = gpu_data.getDeviceContext();
  auto gpu_id = device_ctx.getGpuId();
  auto cuda_ctx = cuda_mgr_->getDeviceContexts().at(gpu_id - start_gpu_id_);
  CHECK(cuda_ctx);
  auto result = source_gpu_data_.try_emplace(
      gpu_id, device_ctx, cuda_ctx, gpu_id, dest_texture_array_index);
  CHECK(result.second) << "Failed to register source gpu";
  result.first->second.textures = std::move(textures);
}

void GLTextureTransferContext::copyTexturesFromDevice(GpuId gpu_id, SyncType sync_type) {
  static const std::string kErrAppendStr = "GL compositing";
#if PROFILE_TRANSFER
  dest_device_ctx_.getCommandExecutor().waitForCompletion(true);
  auto clock_begin = timer_start();
#endif
  auto src_data_itr = source_gpu_data_.find(gpu_id);
  CHECK(src_data_itr != source_gpu_data_.end());
  auto& src_gpu_data = src_data_itr->second;
  uint32_t num_src_textures;
  uint32_t num_dest_textures;
  if (sync_type == SyncType::kRGBA) {
    num_src_textures = 1;
    num_dest_textures = global_ctx_.getNumSamples();
  } else {
    num_src_textures = num_dest_textures = 3;
  }

  CHECK_LE(num_src_textures, src_gpu_data.textures.size());
  CHECK_LE(num_dest_textures, dest_texture_arrays_.size());

  auto texture_array_index = src_gpu_data.dest_texture_array_index;

  // Do the copies
  if (src_gpu_data.gpu_id == dest_gpu_id_) {
    // Just copy into the arrays with glCopyImageSubdata
    gfx::DeviceContext::ContextGuard ctx_guard(&dest_device_ctx_, true);
    for (size_t i = 0; i < num_dest_textures; ++i) {
      if (sync_type == SyncType::kRGBA) {
        global_ctx_.getSeparateMultiSamplesPass()->runPass(
            dest_gpu_id_,
            dest_device_ctx_.getCommandList(),
            SeparateMultiSamplesPass::SourceFramebuffer::kRender,
            SeparateMultiSamplesPass::OutputUsage::kTransferSrc,
            i,
            {},
            {});
      }

      uint32_t src_index = (sync_type == SyncType::kRGBA) ? 0 : i;
      CHECK_GL_ERROR(glCopyImageSubData(
          static_cast<GLint>(src_gpu_data.textures[src_index]->getResourceHandle()),
          static_cast<gl::GLenum>(GL_TEXTURE_2D),
          0,
          0,
          0,
          0,
          static_cast<GLint>(dest_texture_arrays_[i]->getResourceHandle()),
          static_cast<gl::GLenum>(GL_TEXTURE_2D_ARRAY),
          0,
          0,
          0,
          texture_array_index,
          width_,
          height_,
          1));
    }
  } else {
// Use cuda for peer to peer
#if PROFILE_TRANSFER
    CUevent profile_end_event;
    cuEventCreate(&profile_end_event, CU_EVENT_BLOCKING_SYNC);
    ScopeGuard event_cleanup = [&] { cuEventDestroy(profile_end_event); };
#endif

    // Cuda array pointers for the copy
    std::vector<CUarray> dest_cuda_array_ptrs(num_dest_textures);
    std::vector<CUarray> src_cuda_array_ptrs(num_src_textures);

    // Map source resources and get pointers
    gfx::DeviceContext::ContextGuard ctx_guard(&src_gpu_data.device_ctx, true);
    CudaGLStateGuard src_state_guard(src_gpu_data.device_ctx, src_gpu_data.cuda_ctx);
    for (size_t i = 0; i < num_src_textures; ++i) {
      src_state_guard.mapCudaResource(src_gpu_data.cuda_resources[i]);
      CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
          cuGraphicsSubResourceGetMappedArray(
              &src_cuda_array_ptrs[i], src_gpu_data.cuda_resources[i], 0, 0),
          src_gpu_data.gpu_id,
          kErrAppendStr);
    }

    // Map destination resources and get pointers
    ctx_guard.activate(&dest_device_ctx_);
    CudaGLStateGuard dest_state_guard(dest_device_ctx_, dest_cuda_ctx_);
    for (size_t i = 0; i < num_dest_textures; ++i) {
      CHECK_LT(texture_array_index, dest_texture_arrays_[i]->getDepth());
      dest_state_guard.mapCudaResource(dest_cuda_resources_[i]);
      CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
          cuGraphicsSubResourceGetMappedArray(
              &dest_cuda_array_ptrs[i], dest_cuda_resources_[i], texture_array_index, 0),
          dest_gpu_id_,
          kErrAppendStr);
    }

    // Source or dest context can be active for the loop
    if (sync_type == SyncType::kRGBA) {
      // Event to block until cuMemcpy3DPeer is complete. Required to prevent
      // the next loop iteration from overwriting the sample texture by call
      // SeparateMultiSamplePass::runPass
      CUevent copy_complete_event = nullptr;
      ScopeGuard event_cleanup = [&] {
        if (copy_complete_event) {
          cuEventDestroy(copy_complete_event);
        }
      };
      cuEventCreate(&copy_complete_event,
                    CU_EVENT_BLOCKING_SYNC | CU_EVENT_DISABLE_TIMING);

      for (size_t i = 0; i < num_dest_textures; ++i) {
        ctx_guard.activate(&src_gpu_data.device_ctx);
        global_ctx_.getSeparateMultiSamplesPass()->runPass(
            src_gpu_data.gpu_id,
            src_gpu_data.device_ctx.getCommandList(),
            SeparateMultiSamplesPass::SourceFramebuffer::kRender,
            SeparateMultiSamplesPass::OutputUsage::kTransferSrc,
            i,
            {},
            {});

        // Wait for sample extraction to complete by forcing glFinish
        src_gpu_data.device_ctx.getCommandExecutor().waitForCompletion(true);

        CUDA_MEMCPY3D_PEER copy_params = {};
        copy_params.Depth = 1;
        copy_params.Height = height_;
        copy_params.WidthInBytes = width_ * element_size_;
        copy_params.dstArray = dest_cuda_array_ptrs[i];
        copy_params.dstContext = dest_cuda_ctx_;
        copy_params.dstHeight = height_;
        copy_params.dstMemoryType = CU_MEMORYTYPE_ARRAY;
        copy_params.srcArray = src_cuda_array_ptrs[0];
        copy_params.srcContext = src_gpu_data.cuda_ctx;
        copy_params.srcHeight = height_;
        copy_params.srcMemoryType = CU_MEMORYTYPE_ARRAY;

        CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
            cuMemcpy3DPeer(&copy_params), src_gpu_data.gpu_id, kErrAppendStr);

        // Wait for copy to complete
        cuEventRecord(copy_complete_event, 0);
        cuEventSynchronize(copy_complete_event);
      }
    } else {  // SyncType == kID
      for (size_t i = 0; i < num_dest_textures; ++i) {
        CUDA_MEMCPY3D_PEER copy_params = {};
        copy_params.Depth = 1;
        copy_params.Height = height_;
        copy_params.WidthInBytes = width_ * element_size_;
        copy_params.dstArray = dest_cuda_array_ptrs[i];
        copy_params.dstContext = dest_cuda_ctx_;
        copy_params.dstHeight = height_;
        copy_params.dstMemoryType = CU_MEMORYTYPE_ARRAY;
        copy_params.srcArray = src_cuda_array_ptrs[i];
        copy_params.srcContext = src_gpu_data.cuda_ctx;
        copy_params.srcHeight = height_;
        copy_params.srcMemoryType = CU_MEMORYTYPE_ARRAY;

        CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
            cuMemcpy3DPeerAsync(&copy_params, 0), src_gpu_data.gpu_id, kErrAppendStr);
      }
    }

    // Unmap
    // Do this explicitly in the right order to avoid context switch
    // source first since those contexts are active
    src_state_guard.unmapAllCudaResources();
    dest_state_guard.unmapAllCudaResources();

#if PROFILE_TRANSFER
    cuEventRecord(profile_end_event, 0);
    cuEventSynchronize(profile_end_event);
#endif
  }

#if PROFILE_TRANSFER
  dest_device_ctx_.getCommandExecutor().waitForCompletion(true);
  std::cout << "[" << std::setw(4) << std::left << name_ << "] "
            << "Copying from gpu " << src_gpu_data.gpu_id << " to gpu " << dest_gpu_id_;

  auto const wall_time =
      timer_stop<std::chrono::steady_clock::time_point, std::chrono::microseconds>(
          clock_begin);
  std::cout << " - Textures (" << num_dest_textures << ") transfer time: " << wall_time
            << std::endl;
#endif
}

void GLTextureTransferContext::copyTextureArrayFromDevice(
    GpuId gpu_id,
    const gfx::Texture* texture_array,
    uint32_t num_layers_to_copy,
    ArrayLayerTransferredCBFunc layer_transfer_cb) {
  static const std::string kErrAppendStr = "GL compositing";

#if PROFILE_TRANSFER
  dest_device_ctx_.getCommandExecutor().waitForCompletion(true);
  auto clock_begin = timer_start();
#endif  // PROFILE_TRANSFER

  CHECK_GT(dest_texture_arrays_.size(), size_t(0));
  CHECK_LE(texture_array->getWidth(), width_);
  CHECK_LE(texture_array->getHeight(), height_);
  CHECK_LE(num_layers_to_copy, texture_array->getDepth());
  CHECK_EQ(texture_array->getPixelFormat(), dest_texture_arrays_[0]->getPixelFormat());

  // Get source gpu data
  auto src_data_itr = source_gpu_data_.find(gpu_id);
  CHECK(src_data_itr != source_gpu_data_.end());
  auto& src_gpu_data = src_data_itr->second;

  // Map destination resource
  gfx::DeviceContext::ContextGuard ctx_guard(&dest_device_ctx_, true);

  // Don't try and do a local copy, just use the src array directly for local accumulation
  CHECK_NE(gpu_id, dest_gpu_id_)
      << "Attempting local device copy of accumulation TextureArray";

  CudaGLStateGuard dest_state_guard(dest_device_ctx_, dest_cuda_ctx_);
  dest_state_guard.mapCudaResource(dest_cuda_resources_[0]);
  CUarray dest_cuda_array;
  CHECK_RENDER_CUDA_ERRORS_MEMCHECK(cuGraphicsSubResourceGetMappedArray(
                                        &dest_cuda_array, dest_cuda_resources_[0], 0, 0),
                                    dest_gpu_id_,
                                    kErrAppendStr);

  // Map source resource
  ctx_guard.activate(&src_gpu_data.device_ctx);
  CudaGLStateGuard src_state_guard(src_gpu_data.device_ctx, src_gpu_data.cuda_ctx);

  // Source resource
  CUgraphicsResource src_cuda_resource{};

  // Auto clean-up
  ScopeGuard scope_guard = [&] {
    src_state_guard.unmapAllCudaResources();
    dest_state_guard.unmapAllCudaResources();
    destroy_cuda_graphics_resources(gpu_id, src_cuda_resource);
  };

  // Init source resource
  src_cuda_resource = init_cuda_graphics_resource(gpu_id, texture_array);
  src_state_guard.mapCudaResource(src_cuda_resource);
  std::vector<CUarray> src_cuda_arrays(num_layers_to_copy);
  for (uint32_t i = 0; i < num_layers_to_copy; ++i) {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsSubResourceGetMappedArray(&src_cuda_arrays[i], src_cuda_resource, i, 0),
        src_gpu_data.gpu_id,
        kErrAppendStr);
  }

#if PROFILE_TRANSFER
  CUevent end_cuda_event;
  cuEventCreate(&end_cuda_event, CU_EVENT_BLOCKING_SYNC);
#endif

  // Copy one layer at a time
  CUevent layer_copied_cuda_event;
  cuEventCreate(&layer_copied_cuda_event,
                CU_EVENT_BLOCKING_SYNC | CU_EVENT_DISABLE_TIMING);
  for (size_t i = 0; i < num_layers_to_copy; ++i) {
    // Submit copy command
    CUDA_MEMCPY3D_PEER copy_params = {};
    copy_params.Depth = 1;
    copy_params.Height = texture_array->getHeight();
    copy_params.WidthInBytes = texture_array->getWidth() * element_size_;
    copy_params.dstArray = dest_cuda_array;
    copy_params.dstMemoryType = CU_MEMORYTYPE_ARRAY;
    copy_params.srcArray = src_cuda_arrays[i];
    copy_params.srcMemoryType = CU_MEMORYTYPE_ARRAY;

    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuMemcpy3DPeer(&copy_params), src_gpu_data.gpu_id, kErrAppendStr);

    cuEventRecord(layer_copied_cuda_event, 0);
    // Wait for the transfer to complete before running the comp pass
    // Unfortunately there is no equivalent to vulkan semaphores in GL
    cuEventSynchronize(layer_copied_cuda_event);
    layer_transfer_cb(i, {});
  }
  cuEventDestroy(layer_copied_cuda_event);
#if PROFILE_TRANSFER
  cuEventRecord(end_cuda_event, 0);
  cuEventSynchronize(end_cuda_event);
  cuEventDestroy(end_cuda_event);

  dest_device_ctx_.getCommandExecutor().waitForCompletion(true);

  std::cout << "[" << std::setw(4) << std::left << name_ << "] "
            << "Copying from gpu " << src_gpu_data.gpu_id << " to gpu " << dest_gpu_id_;

  auto const wall_time =
      timer_stop<std::chrono::steady_clock::time_point, std::chrono::microseconds>(
          clock_begin);
  std::cout << " - TextureArray (" << num_layers_to_copy
            << " layers) transfer time: " << wall_time << std::endl;
#endif
}

}  // namespace QueryRenderer
