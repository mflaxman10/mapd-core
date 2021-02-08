#include "QueryRenderer/Rendering/Vulkan/VulkanTextureTransferContext.h"

#include "GfxDriver/Drivers/Vulkan/Commands/StagingContext.h"
#include "GfxDriver/Drivers/Vulkan/Commands/VulkanCommandExecutor.h"
#include "GfxDriver/Drivers/Vulkan/Resources/ImageLayoutManager.h"
#include "GfxDriver/Drivers/Vulkan/Resources/Utils.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanResourceManager.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2d.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2dArray.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxInterop/Utils/CudaErrorCheck.h"
#include "QueryRenderer/Rendering/Vulkan/VulkanTextureTransferContextCudaUtils.h"
#include "Shared/scope.h"

#define PROFILE_TRANSFER 0
#if PROFILE_TRANSFER
#include <iostream>
#include "Shared/measure.h"
#endif

#define SKIP_LAYOUT_TRANSITIONS 0

namespace QueryRenderer {

// Current wait time is arbitrary will change to the numeric max once device lost handling
// is in place
static constexpr uint64_t kWaitTime = 5000;

VulkanTextureTransferContext::VulkanTextureTransferContext(
    const CudaMgr_Namespace::CudaMgr* cuda_mgr,
    const gfx::DeviceContext& device_ctx,
    std::string_view name)
    : TextureTransferContext(name)
    , cuda_mgr_{cuda_mgr}
    , start_gpu_id_{static_cast<GpuId>(cuda_mgr->getStartGpu())}
    , dest_device_ctx_{static_cast<const gfx::VulkanDeviceContext&>(device_ctx)}
    , dest_gpu_id_{device_ctx.getGpuId()}
    , dest_cuda_ctx_{nullptr}
    , width_{0}
    , height_{0}
    , element_size_{0}
    , vk_cmd_pool_{std::make_unique<gfx::VulkanCommandPool>(dest_device_ctx_)}
    , cuda_stream_{nullptr}
    , vk_cuda_done_semaphore_{VK_NULL_HANDLE}
    , cu_cuda_done_semaphore_{nullptr} {
  // Get cuda context for compositor gpu
  dest_cuda_ctx_ =
      cuda_mgr_->getDeviceContexts().at(dest_device_ctx_.getGpuId() - start_gpu_id_);

  // Create local CommandPool
  // TODO: These need to move into VulkanDeviceContext to allow sharing them
  vk_cmd_pool_->createPool(dest_device_ctx_.getGraphicsQueue().getFamilyIndex());

  // Create an async cuda stream to run all commands
  CudaStateGuard cuda_state_guard(dest_cuda_ctx_, dest_gpu_id_);
  CHECK_RENDER_CUDA_ERRORS(cuStreamCreate(&cuda_stream_, CU_STREAM_NON_BLOCKING),
                           dest_gpu_id_);

  // Create semaphores to allow syncing in both directions: vulkan->cuda, cuda->vulkan
  init_cuda_vulkan_semaphore(
      dest_device_ctx_, vk_vulkan_done_semaphore_, cu_vulkan_done_semaphore_);
  init_cuda_vulkan_semaphore(
      dest_device_ctx_, vk_cuda_done_semaphore_, cu_cuda_done_semaphore_);
}

VulkanTextureTransferContext::~VulkanTextureTransferContext() {
  destroyResources();

  CudaStateGuard cuda_state_guard(dest_cuda_ctx_, dest_gpu_id_);
  destroy_cuda_vulkan_semaphore(
      dest_device_ctx_, vk_vulkan_done_semaphore_, cu_vulkan_done_semaphore_);
  destroy_cuda_vulkan_semaphore(
      dest_device_ctx_, vk_cuda_done_semaphore_, cu_cuda_done_semaphore_);
  if (cuda_stream_) {
    CHECK_RENDER_CUDA_ERRORS(cuStreamDestroy(cuda_stream_), dest_gpu_id_);
  }

  if (vk_cmd_pool_) {
    vk_cmd_pool_->destroyPool();
    vk_cmd_pool_ = nullptr;
  }
}

void VulkanTextureTransferContext::setDestinationTextureArrays(
    std::vector<gfx::Texture2dArray*>&& texture_arrays) {
  dest_texture_arrays_ = std::move(texture_arrays);
  dest_vk_image_arrays_.clear();
  CHECK_GT(dest_texture_arrays_.size(), 0ULL);

  // Get size in bytes of each pixel and verify all textures have the same size
  element_size_ = gfx::pixelFormatDataSize(dest_texture_arrays_[0]->getPixelFormat());
  for (auto const* texture : dest_texture_arrays_) {
    CHECK_EQ(gfx::pixelFormatDataSize(texture->getPixelFormat()), element_size_);
    dest_vk_image_arrays_.push_back(
        static_cast<const gfx::VulkanTexture2dArray*>(texture)->getImage());
  }
}

void VulkanTextureTransferContext::buildResources(uint32_t width, uint32_t height) {
  width_ = width;
  height_ = height;

  destroyResources();

  // Destination / target resources
  auto pixel_format = dest_texture_arrays_[0]->getPixelFormat();
  peer_copy_dest_texture_ = dest_device_ctx_.getResourceManager().createTexture2d(
      "TransferContext peer copy",
      width_,
      height_,
      pixel_format,
      dest_texture_arrays_[0]->getNumSamples(),
      gfx::ImageUsageBits::kExternalApi | gfx::ImageUsageBits::kTransferSrcBit |
          gfx::ImageUsageBits::kTransferDestBit | gfx::ImageUsageBits::kSampledBit,
      gfx::get_default_sampler_state_for_format(pixel_format));

  peer_copy_dest_vk_image_ =
      static_cast<const gfx::VulkanTexture2d&>(*peer_copy_dest_texture_).getImage();

  dest_device_ctx_.getCommandList()
      .imageMemoryBarrier(*peer_copy_dest_texture_,
                          gfx::ImageMemoryBarrierType::kImageLayout,
                          gfx::ImageLayout::kTransferDst)
      .flush(gfx::CommandList::SubmitType::kWaitComplete);

  CudaStateGuard cuda_state_guard(dest_cuda_ctx_, dest_device_ctx_.getGpuId());

  init_cuda_vulkan_image(
      dest_gpu_id_, *peer_copy_dest_texture_, peer_copy_cuda_resources_);

  // Source resources
  for (auto& gpu_data_itr : source_gpu_data_) {
    auto& gpu_data = gpu_data_itr.second;
    CudaStateGuard cuda_state_guard(gpu_data.cuda_ctx, gpu_data.gpu_id);
    auto num_textures = gpu_data.textures.size();
    gpu_data.cuda_resources.resize(num_textures);
    for (size_t i = 0; i < num_textures; ++i) {
      init_cuda_vulkan_image(
          gpu_data.gpu_id, *gpu_data.textures[i], gpu_data.cuda_resources[i]);
    }
  }
}

void VulkanTextureTransferContext::destroyResources() {
  // Destination / target resources
  CudaStateGuard cuda_state_guard(dest_cuda_ctx_, dest_gpu_id_);

  destroy_cuda_vulkan_image(peer_copy_cuda_resources_, dest_gpu_id_);
  if (peer_copy_dest_texture_) {
    dest_device_ctx_.getResourceManager().destroyTexture2d(
        std::move(peer_copy_dest_texture_));
  }

  // Source resources
  for (auto& gpu_data_itr : source_gpu_data_) {
    auto& gpu_data = gpu_data_itr.second;
    CudaStateGuard cuda_state_guard(gpu_data.cuda_ctx, gpu_data.gpu_id);
    for (auto cuda_resource : gpu_data.cuda_resources) {
      destroy_cuda_vulkan_image(cuda_resource, gpu_data.gpu_id);
    }
    gpu_data.cuda_resources.clear();
  }
}

void VulkanTextureTransferContext::registerSourceDevice(
    RootPerGpuData& gpu_data,
    std::vector<gfx::Texture2d*>&& textures,
    uint32_t dest_texture_array_index) {
  auto const& device_ctx =
      static_cast<const gfx::VulkanDeviceContext&>(gpu_data.getDeviceContext());
  auto gpu_id = device_ctx.getGpuId();
  auto cuda_ctx = cuda_mgr_->getDeviceContexts().at(gpu_id - start_gpu_id_);
  CHECK(cuda_ctx);
  auto result = source_gpu_data_.try_emplace(
      gpu_id, device_ctx, cuda_ctx, gpu_id, dest_texture_array_index);
  CHECK(result.second) << "Failed to register source gpu";
  result.first->second.textures = std::move(textures);
}

void VulkanTextureTransferContext::waitComplete() {
  vk_cmd_pool_->waitForPendingBuffers(kWaitTime);
}

// Copy a Texture2d into a specific layer of a Texture2dArray.
// This method is called after a single texture is copied peer-to-peer by cuda, and then
// needs to be copied into the correct slot of the Texture2dArray
// Synchronization is handled by semaphores. The copy will wait until Cuda is done, then
// signal the VulkanDone semaphore when the copy is complete, which will allow Cuda to
// begin the next Texture2d copy
void VulkanTextureTransferContext::copyTextureToTextureArray(
    gfx::Texture2d& src_texture,
    gfx::Texture2dArray& dst_texture_array,
    uint32_t dst_layer) {
  auto src_image = static_cast<gfx::VulkanTexture2d&>(src_texture).getImage();
  auto dest_image = static_cast<gfx::VulkanTexture2dArray&>(dst_texture_array).getImage();

  auto* cmd_buffer = vk_cmd_pool_->acquireBuffer(dest_device_ctx_.getGraphicsQueue());

#if SKIP_LAYOUT_TRANSITIONS == 0
  static constexpr VkImageSubresourceRange subresource_range{
      VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};

  auto& image_layout_mgr =
      static_cast<gfx::VulkanResourceManager*>(&dest_device_ctx_.getResourceManager())
          ->getImageLayoutManager();

  image_layout_mgr.transitionToLayout(peer_copy_dest_vk_image_,
                                      gfx::ImageLayout::kTransferSrc,
                                      *cmd_buffer,
                                      VK_PIPELINE_STAGE_TRANSFER_BIT,
                                      VK_PIPELINE_STAGE_TRANSFER_BIT,
                                      subresource_range);
#endif

  VkImageCopy copy_region{};
  copy_region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  copy_region.srcSubresource.layerCount = 1;
  copy_region.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  copy_region.dstSubresource.baseArrayLayer = dst_layer;
  copy_region.dstSubresource.layerCount = 1;
  copy_region.extent.width = width_;
  copy_region.extent.height = height_;
  copy_region.extent.depth = 1;

  vkCmdCopyImage(cmd_buffer->getHandle(),
                 src_image,
                 VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                 dest_image,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                 1,
                 &copy_region);

#if SKIP_LAYOUT_TRANSITIONS == 0
  image_layout_mgr.transitionToLayout(peer_copy_dest_vk_image_,
                                      gfx::ImageLayout::kTransferDst,
                                      *cmd_buffer,
                                      VK_PIPELINE_STAGE_TRANSFER_BIT,
                                      VK_PIPELINE_STAGE_TRANSFER_BIT,
                                      subresource_range);
#endif

  vk_cmd_pool_->submitBuffer(cmd_buffer,
                             {vk_cuda_done_semaphore_},
                             {VK_PIPELINE_STAGE_TRANSFER_BIT},
                             {vk_vulkan_done_semaphore_});
}

// During and RGBA or ID composite, when the src gpu is the same as the compositor gpu,
// skip Cuda and just copy the Texture2ds into the Texture2dArray
void VulkanTextureTransferContext::copyLocalTexturesToTextureArrays(
    const std::vector<gfx::Texture2d*>& src_textures,
    const std::vector<gfx::Texture2dArray*>& dst_texture_arrays,
    uint32_t array_layer) {
  std::vector<VkImage> vk_images;
  for (auto const* texture : src_textures) {
    vk_images.push_back(static_cast<const gfx::VulkanTexture2d*>(texture)->getImage());
  }

  auto* cmd_buffer = vk_cmd_pool_->acquireBuffer(dest_device_ctx_.getGraphicsQueue());

#if SKIP_LAYOUT_TRANSITIONS == 0
  auto& image_layout_mgr =
      static_cast<gfx::VulkanResourceManager*>(&dest_device_ctx_.getResourceManager())
          ->getImageLayoutManager();

  auto curr_layout = image_layout_mgr.getCurrentLayout(vk_images[0]);
  VkPipelineStageFlagBits src_stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
  if (curr_layout == gfx::ImageLayout::kTransferSrc ||
      curr_layout == gfx::ImageLayout::kTransferDst) {
    src_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
  }

  image_layout_mgr.transitionToLayout(vk_images,
                                      1,
                                      std::nullopt,
                                      gfx::ImageLayout::kTransferSrc,
                                      *cmd_buffer,
                                      src_stage,
                                      VK_PIPELINE_STAGE_TRANSFER_BIT);
#endif

  VkImageCopy copy_region{};
  copy_region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  copy_region.srcSubresource.layerCount = 1;
  copy_region.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  copy_region.dstSubresource.baseArrayLayer = array_layer;
  copy_region.dstSubresource.layerCount = 1;
  copy_region.extent.width = width_;
  copy_region.extent.height = height_;
  copy_region.extent.depth = 1;

  for (uint32_t i = 0; i < src_textures.size(); ++i) {
    vkCmdCopyImage(cmd_buffer->getHandle(),
                   vk_images[i],
                   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   dest_vk_image_arrays_[i],
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   1,
                   &copy_region);
  }
  vk_cmd_pool_->submitBuffer(cmd_buffer);
}

// RGBA or ID composite, src gpu is different from the compositor gpu
// Use Cuda to copy individual textures 1 at a time, with Vulkan copying the now local
// texture into place in the Texture2dArray
// (There does not appear to be a way to use Cuda to copy directly into the
// Texture2dArray)
void VulkanTextureTransferContext::copyTexturesFromDevice(GpuId gpu_id,
                                                          SyncType sync_type) {
  static const std::string kErrAppendStr = "Vulkan compositing";
#if PROFILE_TRANSFER
  auto clock_begin = timer_start();
#endif  // PROFILE_TRANSFER
  auto src_data_itr = source_gpu_data_.find(gpu_id);
  CHECK(src_data_itr != source_gpu_data_.end());
  auto& src_gpu_data = src_data_itr->second;
  auto num_textures = src_gpu_data.textures.size();
  CHECK_LE(num_textures, dest_texture_arrays_.size());

  // Wait on source gpu to finish
  // TODO: These need to be replaced with semaphores or barriers (or both)
  // when this changes revisit the first loop wait below
  if (sync_type == SyncType::kRGBA) {
    // wait for SeparateMultiSamplesPass
    src_gpu_data.device_ctx.getCommandExecutor().waitForCompletion(false);
  } else if (sync_type == SyncType::kID) {
    // wait for ID texture blit
    auto& staging = src_gpu_data.device_ctx.getStagingContext();
    staging.waitForCompletion();
  }

  auto texture_array_index = src_gpu_data.dest_texture_array_index;
  CudaStateGuard state_guard(dest_cuda_ctx_, dest_gpu_id_);

#if SKIP_LAYOUT_TRANSITIONS == 0
  auto& image_layout_mgr =
      static_cast<gfx::VulkanResourceManager*>(&dest_device_ctx_.getResourceManager())
          ->getImageLayoutManager();
  {
    // Transition compositor texture arrays to transfer dst so we can copy our texture
    // into them after peer copy
    auto* cmd_buffer = vk_cmd_pool_->acquireBuffer(dest_device_ctx_.getGraphicsQueue());
    image_layout_mgr.transitionToLayout(dest_vk_image_arrays_,
                                        dest_texture_arrays_[0]->getDepth(),
                                        std::nullopt,
                                        gfx::ImageLayout::kTransferDst,
                                        *cmd_buffer,
                                        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                        VK_PIPELINE_STAGE_TRANSFER_BIT);
    vk_cmd_pool_->submitBuffer(cmd_buffer, {}, {}, {vk_vulkan_done_semaphore_});
  }
#endif

  // Do the copies
  // Source or dest context can be active for this call
  if (src_gpu_data.gpu_id == dest_gpu_id_) {
    copyLocalTexturesToTextureArrays(
        src_gpu_data.textures, dest_texture_arrays_, texture_array_index);
  } else {
    // Param structs for Cuda wait operations (semaphores)
    CUDA_EXTERNAL_SEMAPHORE_WAIT_PARAMS cuda_wait_params = {};
    cuda_wait_params.flags = 0;
    cuda_wait_params.params.fence.value = 0;

    CUDA_EXTERNAL_SEMAPHORE_SIGNAL_PARAMS cuda_signal_params = {};
    cuda_signal_params.flags = 0;
    cuda_signal_params.params.fence.value = 0;

    for (size_t i = 0; i < num_textures; ++i) {
      // Wait for Vulkan to complete work
      // This will either be the copyTextureToTextureArray from the previous
      // loop iteration, OR the initial layout transition
      // If skipping transitions we do NOT wait here on the first loop iteration which is
      // currently safe due to the uses of waitForCompletion above
      if (i >= SKIP_LAYOUT_TRANSITIONS) {
        CHECK_RENDER_CUDA_ERRORS(
            cuWaitExternalSemaphoresAsync(
                &cu_vulkan_done_semaphore_, &cuda_wait_params, 1, cuda_stream_),
            src_gpu_data.gpu_id);
      }

      auto const& src = src_gpu_data.cuda_resources[i];
      auto const& dst = peer_copy_cuda_resources_;

      // Start the copy
      CHECK_RENDER_CUDA_ERRORS(
          cuMemcpyDtoDAsync(dst.device_ptr,
                            src.device_ptr,
                            std::min(src.memory_size, dst.memory_size),
                            cuda_stream_),
          src_gpu_data.gpu_id);

      // Signal Vulkan when done
      CHECK_RENDER_CUDA_ERRORS(
          cuSignalExternalSemaphoresAsync(
              &cu_cuda_done_semaphore_, &cuda_signal_params, 1, cuda_stream_),
          src_gpu_data.gpu_id);

      // Copy the Texture2d into the destination Texture2dArray
      // Signals Cuda when done
      copyTextureToTextureArray(
          *peer_copy_dest_texture_, *dest_texture_arrays_[i], texture_array_index);
    }
  }

#if SKIP_LAYOUT_TRANSITIONS == 0
  {
    auto* cmd_buffer = vk_cmd_pool_->acquireBuffer(dest_device_ctx_.getGraphicsQueue());
    image_layout_mgr.transitionToLayout(dest_vk_image_arrays_,
                                        dest_texture_arrays_[0]->getDepth(),
                                        std::nullopt,
                                        gfx::ImageLayout::kShaderReadOnly,
                                        *cmd_buffer,
                                        VK_PIPELINE_STAGE_TRANSFER_BIT,
                                        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    vk_cmd_pool_->submitBuffer(cmd_buffer);
  }
#endif

#if PROFILE_TRANSFER
  vk_cmd_pool_->waitForPendingBuffers(kWaitTime);

  std::cout << "[" << std::setw(4) << std::left << name_ << "] "
            << "Copying from gpu " << src_gpu_data.gpu_id << " to gpu " << dest_gpu_id_;

  auto const wall_time =
      timer_stop<std::chrono::steady_clock::time_point, std::chrono::microseconds>(
          clock_begin);
  std::cout << " - Textures (" << num_textures << ") transfer time: " << wall_time
            << std::endl;
#endif
}

// When compositing accumulation, copy the Texture2dArray with a single cuMemCpyAsync
// Unlike RGBA and ID, accumulation resources are rebuilt regularly so we need to
// import the Vulkan image memory into Cuda on every call (fortunately this is cheap)
void VulkanTextureTransferContext::copyTextureArrayFromDevice(
    GpuId src_gpu_id,
    const gfx::Texture2dArray* texture_array,
    uint32_t num_layers_to_copy) {
  static const std::string kErrAppendStr = "Vulkan compositing";

#if PROFILE_TRANSFER
  auto clock_begin = timer_start();
#endif  // PROFILE_TRANSFER

  CHECK_GT(dest_texture_arrays_.size(), size_t{0});
  CHECK_LE(texture_array->getWidth(), width_);
  CHECK_LE(texture_array->getHeight(), height_);
  CHECK_LE(num_layers_to_copy, texture_array->getDepth());
  CHECK_LE(num_layers_to_copy, dest_texture_arrays_[0]->getDepth());
  CHECK_EQ(texture_array->getPixelFormat(), dest_texture_arrays_[0]->getPixelFormat());

  // Get source gpu data
  auto src_data_itr = source_gpu_data_.find(src_gpu_id);
  CHECK(src_data_itr != source_gpu_data_.end());
  auto& src_gpu_data = src_data_itr->second;

  // Don't try and do a local copy, just use the src array directly for local accumulation
  CHECK_NE(src_gpu_data.gpu_id, dest_gpu_id_)
      << "Attempting local device copy of accumulation TextureArray";

  // Import image memory into Cuda
  CudaImportedImage src_cuda_resources = {};
  CudaImportedImage dst_cuda_resources = {};
  CUevent end_cuda_event = nullptr;

  // Auto clean-up
  ScopeGuard scope_guard = [&] {
    destroy_cuda_vulkan_image(src_cuda_resources, src_gpu_id);
    destroy_cuda_vulkan_image(dst_cuda_resources, dest_gpu_id_);
    if (end_cuda_event) {
      CHECK_RENDER_CUDA_ERRORS(cuEventDestroy(end_cuda_event), dest_gpu_id_);
    }
  };

  {
    CudaStateGuard cuda_state_guard(src_gpu_data.cuda_ctx, src_gpu_id);
    init_cuda_vulkan_image(src_gpu_id, *texture_array, src_cuda_resources);
  }

  // Must have the dest device CudaContext active from now on
  CudaStateGuard cuda_state_guard(dest_cuda_ctx_, dest_gpu_id_);
  init_cuda_vulkan_image(dest_gpu_id_, *dest_texture_arrays_[0], dst_cuda_resources);

  // Use a cuda event to wait until copy is complete

  // TODO: Use semaphores to synchronize. This will require passing a semaphore
  // from the MultiGpuCompositor to signal that it's ok to start the accum composite
  // command execution, and it's an open question as to whether we can wait on semaphores
  // on both devices at the same time
  CHECK_RENDER_CUDA_ERRORS(cuEventCreate(&end_cuda_event, CU_EVENT_BLOCKING_SYNC),
                           dest_gpu_id_);

  // Log error if source size < dest size. Since the compositor currently always resizes
  // its accum texture array (dest) to be as small possible, it should never be larger
  // than the source memory. Source memory is often larger than dest memory
  // If / when we change this such that they should be the same size this needs to change
  // to logging inequality
  LOG_IF(ERROR, src_cuda_resources.memory_size < dst_cuda_resources.memory_size)
      << "Source memory size < dest when copying TextureArray to compositor gpu. Src: "
      << src_cuda_resources.memory_size << " Dst: " << dst_cuda_resources.memory_size;

  // We copy the min size. This should always be the dest size, but the min keeps us safe
  // in case the above error event occurs
  CHECK_RENDER_CUDA_ERRORS(cuMemcpyDtoDAsync(dst_cuda_resources.device_ptr,
                                             src_cuda_resources.device_ptr,
                                             std::min(dst_cuda_resources.memory_size,
                                                      src_cuda_resources.memory_size),
                                             cuda_stream_),
                           dest_gpu_id_);

  // Record event and wait for it to signal
  CHECK_RENDER_CUDA_ERRORS(cuEventRecord(end_cuda_event, cuda_stream_), dest_gpu_id_);
  CHECK_RENDER_CUDA_ERRORS(cuEventSynchronize(end_cuda_event), dest_gpu_id_);

#if PROFILE_TRANSFER
  std::cout << "[" << std::setw(4) << std::left << name_ << "] "
            << "Copying from gpu " << src_gpu_id << " to gpu " << dest_gpu_id_;

  auto const wall_time =
      timer_stop<std::chrono::steady_clock::time_point, std::chrono::microseconds>(
          clock_begin);
  std::cout << " - TextureArray (" << num_layers_to_copy
            << " layers) transfer time: " << wall_time << std::endl;
#endif
}

}  // namespace QueryRenderer
