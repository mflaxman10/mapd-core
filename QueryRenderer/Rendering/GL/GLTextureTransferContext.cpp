#include "QueryRenderer/Rendering/GL/GLTextureTransferContext.h"

#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxInterop/Utils/CudaErrorCheck.h"
#include "QueryRenderer/Rendering/GL/GLTransferContextCudaUtils.h"
#include "Shared/scope.h"

#if CUDA_VERSION < 10010
using namespace gl;  // note, we need to do this before importing from cudaGL.h
#endif               // CUDA_VERSION < 10010
#include <cudaGL.h>

namespace QueryRenderer {

GLTextureTransferContext::GLTextureTransferContext(
    const CudaMgr_Namespace::CudaMgr* cuda_mgr,
    const gfx::DeviceContext& device_ctx,
    std::string_view name)
    : TextureTransferContext(name)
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
    std::vector<gfx::Texture2dArray*>&& texture_arrays) {
  dest_texture_arrays_ = texture_arrays;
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
  CudaStateGuard cuda_state_guard(dest_device_ctx_, dest_cuda_ctx_);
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
    CudaStateGuard cuda_state_guard(gpu_data.device_ctx, gpu_data.cuda_ctx);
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
  CudaStateGuard cuda_state_guard(dest_device_ctx_, dest_cuda_ctx_);
  for (auto cuda_resource : dest_cuda_resources_) {
    destroy_cuda_graphics_resources(dest_gpu_id_, cuda_resource);
  }
  dest_cuda_resources_.clear();

  // Source resources
  for (auto& gpu_data_itr : source_gpu_data_) {
    auto& gpu_data = gpu_data_itr.second;
    ctx_guard.activate(&gpu_data.device_ctx);
    CudaStateGuard cuda_state_guard(gpu_data.device_ctx, gpu_data.cuda_ctx);
    for (auto cuda_resource : gpu_data.cuda_resources) {
      destroy_cuda_graphics_resources(gpu_data.gpu_id, cuda_resource);
    }
    gpu_data.cuda_resources.clear();
  }
}

void GLTextureTransferContext::registerSourceDevice(
    RootPerGpuData& gpu_data,
    std::vector<gfx::Texture2d*>&& textures,
    uint32_t dest_texture_array_index) {
  auto const& device_ctx = gpu_data.getDeviceContext();
  auto gpu_id = device_ctx.getGpuId();
  auto cuda_ctx = cuda_mgr_->getDeviceContexts().at(gpu_id - start_gpu_id_);
  CHECK(cuda_ctx);
  auto result = source_gpu_data_.try_emplace(
      gpu_id, device_ctx, cuda_ctx, gpu_id, dest_texture_array_index);
  CHECK(result.second) << "Failed to register source gpu";
  result.first->second.textures = textures;
}

#define PROFILE_TRANSFER 0  // Profiling is not exception safe

void GLTextureTransferContext::copyTexturesFromDevice(GpuId gpu_id) {
  static const std::string kErrAppendStr = "GL compositing";
#if PROFILE_TRANSFER
  auto start_time = timer_start();
#endif
  auto src_data_itr = source_gpu_data_.find(gpu_id);
  CHECK(src_data_itr != source_gpu_data_.end());
  auto& src_gpu_data = src_data_itr->second;
  auto num_textures = src_gpu_data.textures.size();
  CHECK_LE(num_textures, dest_texture_arrays_.size());

  auto texture_array_index = src_gpu_data.dest_texture_array_index;

  // Cuda array pointers for the copy
  std::vector<CUarray> dest_cuda_array_ptrs(num_textures);
  std::vector<CUarray> src_cuda_array_ptrs(num_textures);

  // Map source resources and get pointers
  gfx::DeviceContext::ContextGuard ctx_guard(&src_gpu_data.device_ctx, true);
  auto src_state_guard =
      std::make_unique<CudaStateGuard>(src_gpu_data.device_ctx, src_gpu_data.cuda_ctx);
  for (size_t i = 0; i < num_textures; ++i) {
    src_state_guard->mapCudaResource(src_gpu_data.cuda_resources[i]);
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsSubResourceGetMappedArray(
            &src_cuda_array_ptrs[i], src_gpu_data.cuda_resources[i], 0, 0),
        src_gpu_data.gpu_id,
        kErrAppendStr);
  }

  // Map destination resources and get pointers
  ctx_guard.activate(&dest_device_ctx_);
  auto dest_state_guard =
      std::make_unique<CudaStateGuard>(dest_device_ctx_, dest_cuda_ctx_);
  for (size_t i = 0; i < num_textures; ++i) {
    CHECK_LT(texture_array_index, dest_texture_arrays_[i]->getDepth());
    dest_state_guard->mapCudaResource(dest_cuda_resources_[i]);
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsSubResourceGetMappedArray(
            &dest_cuda_array_ptrs[i], dest_cuda_resources_[i], texture_array_index, 0),
        dest_gpu_id_,
        kErrAppendStr);
  }

#if PROFILE_TRANSFER
  // Create timing events on dest context stream
  CUevent start_cuda_event;
  cuEventCreate(&start_cuda_event, CU_EVENT_BLOCKING_SYNC);
  CUevent end_cuda_event;
  cuEventCreate(&end_cuda_event, CU_EVENT_BLOCKING_SYNC);
  cuEventRecord(start_cuda_event, 0);
#endif

  // Do the copies
  // Source or dest context can be active for this call
  for (size_t i = 0; i < num_textures; ++i) {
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

  // Unmap
  // Do this explicitly in the right order to avoid context switch
  // destination first since those contexts are active
  dest_state_guard->unmapAllCudaResources();
  src_state_guard->unmapAllCudaResources();

// Timing
#if PROFILE_TRANSFER
  cuEventRecord(end_cuda_event, 0);
  cuEventSynchronize(end_cuda_event);
  float cuda_duration;
  cuEventElapsedTime(&cuda_duration, start_cuda_event, end_cuda_event);
  std::cout << "copyTextureToTextureArray total gpu time: " << cuda_duration << " (ms)"
            << std::endl;
  cuEventDestroy(start_cuda_event);
  cuEventDestroy(end_cuda_event);

  auto duration = timer_stop(start_time);
  std::cout << "copyTextureToTextureArray total cpu time: " << duration << " (ms)"
            << std::endl;
#endif
}

void GLTextureTransferContext::copyTextureArrayFromDevice(
    GpuId gpu_id,
    const gfx::Texture2dArray* texture_array,
    uint32_t num_layers_to_copy) {
  static const std::string kErrAppendStr = "GL compositing";

  CHECK_GT(dest_texture_arrays_.size(), size_t(0));
  CHECK_LE(texture_array->getWidth(), width_);
  CHECK_LE(texture_array->getHeight(), height_);
  CHECK_LE(num_layers_to_copy, texture_array->getDepth());
  CHECK_LE(num_layers_to_copy, dest_texture_arrays_[0]->getDepth());
  CHECK_EQ(texture_array->getPixelFormat(), dest_texture_arrays_[0]->getPixelFormat());

  // Get source gpu data
  auto src_data_itr = source_gpu_data_.find(gpu_id);
  CHECK(src_data_itr != source_gpu_data_.end());
  auto& src_gpu_data = src_data_itr->second;

  // Map destination resource
  gfx::DeviceContext::ContextGuard ctx_guard(&dest_device_ctx_, true);
  auto dest_state_guard =
      std::make_unique<CudaStateGuard>(dest_device_ctx_, dest_cuda_ctx_);
  dest_state_guard->mapCudaResource(dest_cuda_resources_[0]);
  std::vector<CUarray> dest_cuda_arrays(num_layers_to_copy);
  for (uint32_t i = 0; i < num_layers_to_copy; ++i) {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsSubResourceGetMappedArray(
            &dest_cuda_arrays[i], dest_cuda_resources_[0], i, 0),
        dest_gpu_id_,
        kErrAppendStr);
  }

  // Map source resource
  ctx_guard.activate(&src_gpu_data.device_ctx);
  auto src_state_guard =
      std::make_unique<CudaStateGuard>(src_gpu_data.device_ctx, src_gpu_data.cuda_ctx);

  // Source resource
  CUgraphicsResource src_cuda_resource{};

  // Auto clean-up
  ScopeGuard scope_guard = [&] {
    src_state_guard->unmapAllCudaResources();
    dest_state_guard->unmapAllCudaResources();
    destroy_cuda_graphics_resources(gpu_id, src_cuda_resource);
  };

  // Init source resource
  src_cuda_resource = init_cuda_graphics_resource(gpu_id, texture_array);
  src_state_guard->mapCudaResource(src_cuda_resource);
  std::vector<CUarray> src_cuda_arrays(num_layers_to_copy);
  for (uint32_t i = 0; i < num_layers_to_copy; ++i) {
    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuGraphicsSubResourceGetMappedArray(&src_cuda_arrays[i], src_cuda_resource, i, 0),
        src_gpu_data.gpu_id,
        kErrAppendStr);
  }

  // Copy one layer at a time
  // @TODO(se/scb) find out how to copy the entire array
  for (size_t i = 0; i < num_layers_to_copy; ++i) {
    // Submit copy command
    CUDA_MEMCPY3D_PEER copy_params = {};
    copy_params.Depth = 1;
    copy_params.Height = texture_array->getHeight();
    copy_params.WidthInBytes = texture_array->getWidth() * element_size_;
    copy_params.dstArray = dest_cuda_arrays[i];
    copy_params.dstMemoryType = CU_MEMORYTYPE_ARRAY;
    copy_params.srcArray = src_cuda_arrays[i];
    copy_params.srcMemoryType = CU_MEMORYTYPE_ARRAY;

    CHECK_RENDER_CUDA_ERRORS_MEMCHECK(
        cuMemcpy3DPeerAsync(&copy_params, 0), src_gpu_data.gpu_id, kErrAppendStr);
  }
}

}  // namespace QueryRenderer
