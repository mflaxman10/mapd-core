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
    , width_{0u}
    , height_{0u}
    , element_size_{0ull}
    , use_buffer_peer_copying_{false}
    , peer_copy_dest_vk_image_{VK_NULL_HANDLE}
    , peer_copy_dest_vk_buffer_{VK_NULL_HANDLE}
    , vk_cmd_pool_{std::make_unique<gfx::VulkanCommandPool>(dest_device_ctx_)}
    , cuda_stream_{nullptr}
    , vk_vulkan_done_semaphore_{VK_NULL_HANDLE}
    , cu_vulkan_done_semaphore_{nullptr}
    , vk_cuda_done_semaphore_{VK_NULL_HANDLE}
    , cu_cuda_done_semaphore_{nullptr} {
  // Get cuda context for compositor gpu
  dest_cuda_ctx_ =
      cuda_mgr_->getDeviceContexts().at(dest_device_ctx_.getGpuId() - start_gpu_id_);

  // use buffer copying for peer to peer on Kepler
  use_buffer_peer_copying_ = !cuda_mgr_->isArchMaxwellOrLaterForAll();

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

  CudaStateGuard cuda_state_guard(dest_cuda_ctx_, dest_device_ctx_.getGpuId());
  gfx::BufferCreateInfo buffer_ci = {};

  if (use_buffer_peer_copying_) {
    buffer_ci.access_type = gfx::BufferAccessType::kExternalApi;
    buffer_ci.usage =
        gfx::BufferUsageBits::kTransferSrcBit | gfx::BufferUsageBits::kTransferDestBit;
    buffer_ci.size = width_ * height_ * gfx::pixelFormatDataSize(pixel_format);
    peer_copy_dest_buffer_ = dest_device_ctx_.getResourceManager().createBaseBuffer(
        "TransferContext peer copy dest", buffer_ci);
    peer_copy_dest_vk_buffer_ =
        reinterpret_cast<VkBuffer>(peer_copy_dest_buffer_->getResourceHandle());

    init_cuda_vulkan_buffer(
        dest_gpu_id_, *peer_copy_dest_buffer_, peer_copy_cuda_resources_);
  } else {
    peer_copy_dest_texture_ = dest_device_ctx_.getResourceManager().createTexture2d(
        "TransferContext peer copy dest",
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

    init_cuda_vulkan_image(
        dest_gpu_id_, *peer_copy_dest_texture_, peer_copy_cuda_resources_);
  }

  // Source resources
  for (auto& gpu_data_itr : source_gpu_data_) {
    auto& gpu_data = gpu_data_itr.second;
    CudaStateGuard cuda_state_guard(gpu_data.cuda_ctx, gpu_data.gpu_id);
    auto num_textures = gpu_data.textures.size();
    gpu_data.cuda_resources.resize(num_textures);
    if (use_buffer_peer_copying_) {
      auto& resource_mgr = gpu_data.device_ctx.getResourceManager();
      gpu_data.peer_copy_buffer =
          resource_mgr.createBaseBuffer("TransferContext peer copy src", buffer_ci);
      gpu_data.peer_copy_vk_buffer =
          reinterpret_cast<VkBuffer>(gpu_data.peer_copy_buffer->getResourceHandle());
      init_cuda_vulkan_buffer(
          gpu_data.gpu_id, *gpu_data.peer_copy_buffer, gpu_data.peer_copy_cuda_resources);
    } else {
      for (size_t i = 0; i < num_textures; ++i) {
        init_cuda_vulkan_image(
            gpu_data.gpu_id, *gpu_data.textures[i], gpu_data.cuda_resources[i]);
      }
    }
  }
}

void VulkanTextureTransferContext::destroyResources() {
  // Destination / target resources
  CudaStateGuard cuda_state_guard(dest_cuda_ctx_, dest_gpu_id_);

  destroy_cuda_imported_memory(peer_copy_cuda_resources_, dest_gpu_id_);
  if (peer_copy_dest_buffer_) {
    dest_device_ctx_.getResourceManager().destroyBaseBuffer(
        std::move(peer_copy_dest_buffer_));
  }
  if (peer_copy_dest_texture_) {
    dest_device_ctx_.getResourceManager().destroyTexture2d(
        std::move(peer_copy_dest_texture_));
  }

  // Source resources
  for (auto& gpu_data_itr : source_gpu_data_) {
    auto& gpu_data = gpu_data_itr.second;
    CudaStateGuard cuda_state_guard(gpu_data.cuda_ctx, gpu_data.gpu_id);
    for (auto cuda_resource : gpu_data.cuda_resources) {
      destroy_cuda_imported_memory(cuda_resource, gpu_data.gpu_id);
    }
    gpu_data.cuda_resources.clear();
    if (use_buffer_peer_copying_) {
      if (gpu_data.peer_copy_buffer) {
        destroy_cuda_imported_memory(gpu_data.peer_copy_cuda_resources, gpu_data.gpu_id);
        gpu_data.device_ctx.getResourceManager().destroyBaseBuffer(
            std::move(gpu_data.peer_copy_buffer));
      }
    }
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
  auto [new_data_itr, did_emplace] = source_gpu_data_.try_emplace(
      gpu_id, device_ctx, cuda_ctx, gpu_id, dest_texture_array_index);
  CHECK(did_emplace) << "Failed to register source gpu";
  auto& new_data = new_data_itr->second;
  new_data.textures = std::move(textures);
  for (auto const* tex : new_data.textures) {
    new_data.vk_images.push_back(
        static_cast<const gfx::VulkanTexture2d*>(tex)->getImage());
  }
}

void VulkanTextureTransferContext::waitComplete() {
  vk_cmd_pool_->waitForPendingBuffers(kWaitTime);
}

void VulkanTextureTransferContext::transitionSrcTexture(SourceGpuData& src_gpu_data,
                                                        const uint32_t texture_index,
                                                        gfx::ImageLayout layout) {
  auto& src_cmd_pool = static_cast<gfx::VulkanCommandExecutor&>(
                           src_gpu_data.device_ctx.getCommandExecutor())
                           .getCommandPool();
  auto& src_layout_mgr = static_cast<gfx::VulkanResourceManager*>(
                             &src_gpu_data.device_ctx.getResourceManager())
                             ->getImageLayoutManager();
  static constexpr VkImageSubresourceRange subresource_range{
      VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};

  auto* cmd_buffer =
      src_cmd_pool.acquireBuffer(src_gpu_data.device_ctx.getGraphicsQueue());
  src_layout_mgr.transitionToLayout(src_gpu_data.vk_images[texture_index],
                                    gfx::ImageLayout::kTransferSrc,
                                    *cmd_buffer,
                                    std::nullopt,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT,
                                    subresource_range);
  src_cmd_pool.submitBuffer(cmd_buffer);
  src_cmd_pool.waitForPendingBuffers(kWaitTime);
}

// Copy a Texture2d into a specific layer of a Texture2dArray.
// This method is called after a single texture is copied peer-to-peer by cuda, and then
// needs to be copied into the correct slot of the Texture2dArray
// Synchronization is handled by semaphores. The copy will wait until Cuda is done, then
// signal the VulkanDone semaphore when the copy is complete, which will allow Cuda to
// begin the next Texture2d copy
void VulkanTextureTransferContext::copyDstTextureToDstTextureArray(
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

void VulkanTextureTransferContext::copyDstBufferToDstTextureArray(
    gfx::Texture2dArray& dst_texture_array,
    uint32_t dst_layer,
    VkImageLayout dst_layout) {
  auto dest_image = static_cast<gfx::VulkanTexture2dArray&>(dst_texture_array).getImage();
  auto* cmd_buffer = vk_cmd_pool_->acquireBuffer(dest_device_ctx_.getGraphicsQueue());

  VkBufferImageCopy copy_region = {};
  copy_region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  copy_region.imageSubresource.layerCount = 1;
  copy_region.imageSubresource.baseArrayLayer = dst_layer;
  copy_region.imageExtent.width = width_;
  copy_region.imageExtent.height = height_;
  copy_region.imageExtent.depth = 1;

  vkCmdCopyBufferToImage(cmd_buffer->getHandle(),
                         peer_copy_dest_vk_buffer_,
                         dest_image,
                         dst_layout,
                         1,
                         &copy_region);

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

  image_layout_mgr.transitionToLayout(vk_images,
                                      1,
                                      std::nullopt,
                                      gfx::ImageLayout::kTransferSrc,
                                      *cmd_buffer,
                                      std::nullopt,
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
  auto& dest_layout_mgr =
      static_cast<gfx::VulkanResourceManager*>(&dest_device_ctx_.getResourceManager())
          ->getImageLayoutManager();
  {
    // Transition compositor texture arrays to transfer dst so we can copy our texture
    // into them after peer copy
    auto* cmd_buffer = vk_cmd_pool_->acquireBuffer(dest_device_ctx_.getGraphicsQueue());
    dest_layout_mgr.transitionToLayout(dest_vk_image_arrays_,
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

    auto const& dst_memory = peer_copy_cuda_resources_;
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

      if (use_buffer_peer_copying_ && i > 0) {
        // wait for previous copy to complete before starting src image to buffer copy
        CHECK_RENDER_CUDA_ERRORS(cuStreamSynchronize(cuda_stream_), src_gpu_data.gpu_id);
      }

      CudaImportedMemory* src_memory;
      if (use_buffer_peer_copying_) {
        // Copy the src texture to its intermediate buffer
        // This is a blocking call since we can't use semaphores on the src
#if SKIP_LAYOUT_TRANSITIONS == 0
        transitionSrcTexture(src_gpu_data, i, gfx::ImageLayout::kTransferSrc);
#endif
        copySrcImageToSrcBuffer(
            src_gpu_data,
            reinterpret_cast<VkImage>(src_gpu_data.textures[i]->getResourceHandle()),
            0,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        src_memory = &src_gpu_data.peer_copy_cuda_resources;
      } else {
        src_memory = &src_gpu_data.cuda_resources[i];
      }

      // Start the copy
      CHECK_RENDER_CUDA_ERRORS(
          cuMemcpyDtoDAsync(dst_memory.device_ptr,
                            src_memory->device_ptr,
                            std::min(src_memory->memory_size, dst_memory.memory_size),
                            cuda_stream_),
          dest_gpu_id_);

      // Signal Vulkan when done
      CHECK_RENDER_CUDA_ERRORS(
          cuSignalExternalSemaphoresAsync(
              &cu_cuda_done_semaphore_, &cuda_signal_params, 1, cuda_stream_),
          dest_gpu_id_);

      // Copy the Buffer or Texture2d into the destination Texture2dArray
      // Signals Cuda when done
      if (use_buffer_peer_copying_) {
        copyDstBufferToDstTextureArray(*dest_texture_arrays_[i],
                                       texture_array_index,
                                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
      } else {
        copyDstTextureToDstTextureArray(
            *peer_copy_dest_texture_, *dest_texture_arrays_[i], texture_array_index);
      }
    }
  }

#if SKIP_LAYOUT_TRANSITIONS == 0
  {
    auto* cmd_buffer = vk_cmd_pool_->acquireBuffer(dest_device_ctx_.getGraphicsQueue());
    dest_layout_mgr.transitionToLayout(dest_vk_image_arrays_,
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

  // Don't try and do a local copy, just use the src array directly for local
  // accumulation
  CHECK_NE(src_gpu_data.gpu_id, dest_gpu_id_)
      << "Attempting local device copy of accumulation TextureArray";

  // Sanity checks are done, now either use the intermediate buffer copy (Kepler), or just
  // do a DtoD copy of the full array (Maxwell+)
  if (use_buffer_peer_copying_) {
    copyTextureArrayFromDeviceViaBuffer(src_gpu_data, texture_array, num_layers_to_copy);
    return;
  }

#if PROFILE_TRANSFER
  auto clock_begin = timer_start();
#endif  // PROFILE_TRANSFER

  // Import image memory into Cuda
  CudaImportedMemory src_cuda_resources = {};
  CudaImportedMemory dst_cuda_resources = {};
  CUevent end_cuda_event = nullptr;

  // Auto clean-up
  ScopeGuard scope_guard = [&] {
    {
      CudaStateGuard cuda_state_guard(src_gpu_data.cuda_ctx, src_gpu_id);
      destroy_cuda_imported_memory(src_cuda_resources, src_gpu_id);
    }
    {
      CudaStateGuard cuda_state_guard(dest_cuda_ctx_, dest_gpu_id_);
      destroy_cuda_imported_memory(dst_cuda_resources, dest_gpu_id_);
      if (end_cuda_event) {
        CHECK_RENDER_CUDA_ERRORS(cuEventDestroy(end_cuda_event), dest_gpu_id_);
      }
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

void VulkanTextureTransferContext::copySrcImageToSrcBuffer(SourceGpuData& src_gpu_data,
                                                           VkImage src_image,
                                                           uint32_t layer_index,
                                                           VkImageLayout src_layout) {
  VkBufferImageCopy copy_region = {};
  copy_region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  copy_region.imageSubresource.layerCount = 1;
  copy_region.imageSubresource.baseArrayLayer = layer_index;
  copy_region.imageExtent.width = width_;
  copy_region.imageExtent.height = height_;
  copy_region.imageExtent.depth = 1;

  auto& src_cmd_pool = static_cast<gfx::VulkanCommandExecutor&>(
                           src_gpu_data.device_ctx.getCommandExecutor())
                           .getCommandPool();
  src_cmd_pool.waitForPendingBuffers(kWaitTime);
  auto* cmd_buffer =
      src_cmd_pool.acquireBuffer(src_gpu_data.device_ctx.getGraphicsQueue());

  vkCmdCopyImageToBuffer(cmd_buffer->getHandle(),
                         src_image,
                         src_layout,
                         src_gpu_data.peer_copy_vk_buffer,
                         1,
                         &copy_region);

  src_cmd_pool.submitBuffer(cmd_buffer);
  src_cmd_pool.waitForPendingBuffers(kWaitTime);
}

void VulkanTextureTransferContext::copyTextureArrayFromDeviceViaBuffer(
    SourceGpuData& src_gpu_data,
    const gfx::Texture2dArray* src_texture_array,
    uint32_t num_layers_to_copy) {
#if PROFILE_TRANSFER
  auto clock_begin = timer_start();
#endif  // PROFILE_TRANSFER

  CudaStateGuard state_guard(dest_cuda_ctx_, dest_gpu_id_);

  // Param structs for Cuda wait operations (semaphores)
  CUDA_EXTERNAL_SEMAPHORE_WAIT_PARAMS cuda_wait_params = {};
  cuda_wait_params.flags = 0;
  cuda_wait_params.params.fence.value = 0;

  CUDA_EXTERNAL_SEMAPHORE_SIGNAL_PARAMS cuda_signal_params = {};
  cuda_signal_params.flags = 0;
  cuda_signal_params.params.fence.value = 0;

  auto& src = src_gpu_data.peer_copy_cuda_resources;
  auto src_image = reinterpret_cast<VkImage>(src_texture_array->getResourceHandle());
  auto const& dst = peer_copy_cuda_resources_;

  // Loop over each layer in the TextureArray
  // Copy the source layer into the source buffer using Vulkan
  // Copy the source buffer to the dest buffer using Cuda
  // Copy the dest buffer into the dest layer using Vulkan
  for (size_t i = 0; i < num_layers_to_copy; ++i) {
    if (i > 0) {
      // Wait for dest gpu to be ready
      CHECK_RENDER_CUDA_ERRORS(
          cuWaitExternalSemaphoresAsync(
              &cu_vulkan_done_semaphore_, &cuda_wait_params, 1, cuda_stream_),
          src_gpu_data.gpu_id);

      // wait for previous copy to complete before starting src image to buffer copy
      CHECK_RENDER_CUDA_ERRORS(cuStreamSynchronize(cuda_stream_), src_gpu_data.gpu_id);
    }

    // Copy the src texture to its intermediate buffer
    // This is a blocking call since we can't use semaphores on the src
    copySrcImageToSrcBuffer(src_gpu_data, src_image, i, VK_IMAGE_LAYOUT_GENERAL);

    // Start the peer-to-peer copy
    CHECK_RENDER_CUDA_ERRORS(cuMemcpyDtoDAsync(dst.device_ptr,
                                               src.device_ptr,
                                               std::min(src.memory_size, dst.memory_size),
                                               cuda_stream_),
                             dest_gpu_id_);

    // Signal Vulkan when done
    CHECK_RENDER_CUDA_ERRORS(
        cuSignalExternalSemaphoresAsync(
            &cu_cuda_done_semaphore_, &cuda_signal_params, 1, cuda_stream_),
        dest_gpu_id_);

    // Copy the Buffer or Texture2d into the destination Texture2dArray
    // Signals Cuda when done
    copyDstBufferToDstTextureArray(*dest_texture_arrays_[0], i, VK_IMAGE_LAYOUT_GENERAL);
  }

#if PROFILE_TRANSFER
  vk_cmd_pool_->waitForPendingBuffers(kWaitTime);

  std::cout << "[" << std::setw(4) << std::left << name_ << "] "
            << "Copying from gpu " << src_gpu_data.gpu_id << " to gpu " << dest_gpu_id_;

  auto const wall_time =
      timer_stop<std::chrono::steady_clock::time_point, std::chrono::microseconds>(
          clock_begin);
  std::cout << " - Layers (" << num_layers_to_copy << ") transfer time: " << wall_time
            << std::endl;
#endif
}

}  // namespace QueryRenderer
