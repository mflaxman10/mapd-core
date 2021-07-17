#include "QueryRenderer/Rendering/Vulkan/VulkanTextureTransferContext.h"

#include <cuda.h>

#include "GfxDriver/Drivers/Vulkan/Commands/StagingContext.h"
#include "GfxDriver/Drivers/Vulkan/Commands/VulkanCommandExecutor.h"
#include "GfxDriver/Drivers/Vulkan/Commands/VulkanTimeouts.h"
#include "GfxDriver/Drivers/Vulkan/Resources/ImageLayoutManager.h"
#include "GfxDriver/Drivers/Vulkan/Resources/Utils.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanResourceManager.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2d.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2dArray.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxInterop/Utils/CudaErrorCheck.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/Rendering/SeparateMultiSamplesPass.h"
#include "QueryRenderer/Rendering/Vulkan/VulkanTextureTransferContextCudaUtils.h"
#include "Shared/nvtx_helpers.h"
#include "Shared/scope.h"

#define PROFILE_TRANSFER 0
#if PROFILE_TRANSFER
#include <iostream>
#include "Shared/measure.h"
#endif

#define SKIP_LAYOUT_TRANSITIONS 0

namespace QueryRenderer {

VulkanTextureTransferContext::VulkanTextureTransferContext(
    const GlobalRenderContext& global_ctx,
    const CudaMgr_Namespace::CudaMgr* cuda_mgr,
    const gfx::DeviceContext& device_ctx,
    std::string_view name)
    : TextureTransferContext(name)
    , global_ctx_{global_ctx}
    , cuda_mgr_{cuda_mgr}
    , start_gpu_id_{static_cast<GpuId>(cuda_mgr->getStartGpu())}
    , dest_device_ctx_{static_cast<const gfx::VulkanDeviceContext&>(device_ctx)}
    , dest_gpu_id_{device_ctx.getGpuId()}
    , dest_cuda_ctx_{nullptr}
    , width_{0u}
    , height_{0u}
    , peer_copy_dest_vk_buffer_{VK_NULL_HANDLE}
    , peer_copy_cuda_resources_{nullptr}
    , peer_copy_complete_event_{nullptr}
    , vk_cmd_pool_{dest_device_ctx_.getCommandPool(
          gfx::VulkanDeviceContext::CommandPoolSelector::kMultiGpuTransfer)}
    , dest_cuda_stream_{nullptr}
    , vk_vulkan_done_semaphore_{VK_NULL_HANDLE}
    , cu_vulkan_done_semaphore_{nullptr}
    , vk_cuda_done_semaphore_{VK_NULL_HANDLE}
    , cu_cuda_done_semaphore_{nullptr} {
  // Get cuda context for compositor gpu
  dest_cuda_ctx_ =
      cuda_mgr_->getDeviceContexts().at(dest_device_ctx_.getGpuId() - start_gpu_id_);

  // Create an async cuda stream to run all commands
  CudaStateGuard cuda_state_guard(dest_cuda_ctx_, dest_gpu_id_);
  CHECK_RENDER_CUDA_ERRORS(cuStreamCreate(&dest_cuda_stream_, CU_STREAM_NON_BLOCKING),
                           dest_gpu_id_);
  nvtx_helpers::name_cuda_stream(
      dest_cuda_stream_, (std::string("Compositor dest ") + std::string(name)).c_str());

  // Create semaphores to allow syncing in both directions: vulkan->cuda, cuda->vulkan
  init_cuda_vulkan_semaphore(dest_device_ctx_,
                             vk_vulkan_done_semaphore_,
                             cu_vulkan_done_semaphore_,
                             std::string(name) + ", Vulkan Done");
  init_cuda_vulkan_semaphore(dest_device_ctx_,
                             vk_cuda_done_semaphore_,
                             cu_cuda_done_semaphore_,
                             std::string(name) + ", CUDA Done");
}

VulkanTextureTransferContext::~VulkanTextureTransferContext() {
  destroyResources();

  CudaStateGuard cuda_state_guard(dest_cuda_ctx_, dest_gpu_id_);
  destroy_cuda_vulkan_semaphore(
      dest_device_ctx_, vk_vulkan_done_semaphore_, cu_vulkan_done_semaphore_);
  destroy_cuda_vulkan_semaphore(
      dest_device_ctx_, vk_cuda_done_semaphore_, cu_cuda_done_semaphore_);
  if (dest_cuda_stream_) {
    CHECK_RENDER_CUDA_ERRORS(cuStreamDestroy(dest_cuda_stream_), dest_gpu_id_);
  }
}

void VulkanTextureTransferContext::buildResources(uint32_t width, uint32_t height) {
  width_ = width;
  height_ = height;

  destroyResources();

  // Destination / target resources
  CudaStateGuard cuda_state_guard(dest_cuda_ctx_, dest_device_ctx_.getGpuId());
  gfx::BufferCreateInfo buffer_ci = {};

  buffer_ci.access_type = gfx::BufferAccessType::kExternalApi;
  buffer_ci.usage =
      gfx::BufferUsageBits::kTransferSrcBit | gfx::BufferUsageBits::kTransferDestBit;
  buffer_ci.size = width_ * height_ * 4;  // All sources are 4 bytes per pixel
  peer_copy_dest_buffer_ = dest_device_ctx_.getResourceManager().createBaseBuffer(
      "TransferContext peer copy dest", buffer_ci);
  peer_copy_dest_vk_buffer_ =
      reinterpret_cast<VkBuffer>(peer_copy_dest_buffer_->getResourceHandle());

  init_cuda_vulkan_buffer(
      dest_gpu_id_, *peer_copy_dest_buffer_, peer_copy_cuda_resources_);

  CHECK_RENDER_CUDA_ERRORS(
      cuEventCreate(&peer_copy_complete_event_, CU_EVENT_DISABLE_TIMING), dest_gpu_id_);

  // Source resources
  // Only needed if src_gpu != dest_gpu
  for (auto& gpu_data_itr : source_gpu_data_) {
    auto& gpu_data = gpu_data_itr.second;
    if (gpu_data.gpu_id != dest_gpu_id_) {
      CudaStateGuard cuda_state_guard(gpu_data.cuda_ctx, gpu_data.gpu_id);
      gpu_data.peer_copy_buffer =
          gpu_data.device_ctx.getResourceManager().createBaseBuffer(
              "TransferContext peer copy src", buffer_ci);
      gpu_data.peer_copy_vk_buffer =
          reinterpret_cast<VkBuffer>(gpu_data.peer_copy_buffer->getResourceHandle());
      init_cuda_vulkan_buffer(
          gpu_data.gpu_id, *gpu_data.peer_copy_buffer, gpu_data.peer_copy_cuda_resources);

      // base name for source resources
      const std::string base_name("comp src " + std::to_string(gpu_data.gpu_id));

      // Create semaphore to signal src image ready for copy to buffer
      // e.g. SeparateMultiSamplesPass is finished extracting the sample
      gpu_data.vk_src_get_next_sample_semaphore =
          init_vulkan_semaphore(gpu_data.device_ctx, base_name + " src get next sample");

      // Cuda stream and Vulkan semaphore for synchronizing commands on the source gpu
      CHECK_RENDER_CUDA_ERRORS(
          cuStreamCreate(&gpu_data.cuda_stream, CU_STREAM_NON_BLOCKING), gpu_data.gpu_id);
      nvtx_helpers::name_cuda_stream(dest_cuda_stream_, base_name.c_str());

      // Semaphore to signal src gpu when peer copy is done
      init_cuda_vulkan_semaphore(gpu_data.device_ctx,
                                 gpu_data.vk_peer_copy_done_semaphore,
                                 gpu_data.cu_peer_copy_done_semaphore,
                                 base_name + " peer copy done");

      // Semaphore to signal when src image to buffer copy done
      init_cuda_vulkan_semaphore(gpu_data.device_ctx,
                                 gpu_data.vk_src_begin_peer_copy_semaphore,
                                 gpu_data.cu_src_begin_peer_copy_semaphore,
                                 base_name + " begin peer copy");

      CHECK_RENDER_CUDA_ERRORS(
          cuEventCreate(&gpu_data.src_begin_peer_copy_event, CU_EVENT_DISABLE_TIMING),
          gpu_data.gpu_id);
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

  if (peer_copy_complete_event_) {
    CHECK_RENDER_CUDA_ERRORS(cuEventDestroy(peer_copy_complete_event_), dest_gpu_id_);
    peer_copy_complete_event_ = nullptr;
  }

  // Source resources
  for (auto& gpu_data_itr : source_gpu_data_) {
    auto& gpu_data = gpu_data_itr.second;
    auto gpu_id = gpu_data.gpu_id;
    CudaStateGuard cuda_state_guard(gpu_data.cuda_ctx, gpu_id);
    if (gpu_data.peer_copy_buffer) {
      destroy_cuda_imported_memory(gpu_data.peer_copy_cuda_resources, gpu_id);
      gpu_data.device_ctx.getResourceManager().destroyBaseBuffer(
          std::move(gpu_data.peer_copy_buffer));
    }

    if (gpu_data.vk_src_get_next_sample_semaphore) {
      vkDestroySemaphore(gpu_data.device_ctx.getHandle(),
                         gpu_data.vk_src_get_next_sample_semaphore,
                         nullptr);
      gpu_data.vk_src_get_next_sample_semaphore = VK_NULL_HANDLE;
    }

    if (gpu_data.cuda_stream) {
      CHECK_RENDER_CUDA_ERRORS(cuStreamDestroy(gpu_data.cuda_stream), gpu_id);
      gpu_data.cuda_stream = nullptr;
    }

    destroy_cuda_vulkan_semaphore(gpu_data.device_ctx,
                                  gpu_data.vk_peer_copy_done_semaphore,
                                  gpu_data.cu_peer_copy_done_semaphore);
    destroy_cuda_vulkan_semaphore(gpu_data.device_ctx,
                                  gpu_data.vk_src_begin_peer_copy_semaphore,
                                  gpu_data.cu_src_begin_peer_copy_semaphore);
    if (gpu_data.src_begin_peer_copy_event) {
      CHECK_RENDER_CUDA_ERRORS(cuEventDestroy(gpu_data.src_begin_peer_copy_event),
                               gpu_data.gpu_id);
    }
  }
}

void VulkanTextureTransferContext::registerSourceDevice(
    const RootPerGpuData& gpu_data,
    const std::vector<const gfx::Texture2d*>& src_id_textures,
    uint32_t texture_array_index) {
  auto const& device_ctx =
      static_cast<const gfx::VulkanDeviceContext&>(gpu_data.getDeviceContext());
  auto gpu_id = device_ctx.getGpuId();
  auto cuda_ctx = cuda_mgr_->getDeviceContexts().at(gpu_id - start_gpu_id_);
  CHECK(cuda_ctx);

  auto [new_data_itr, did_emplace] =
      source_gpu_data_.try_emplace(gpu_id, device_ctx, cuda_ctx, texture_array_index);
  CHECK(did_emplace) << "Failed to register source gpu";
  auto& new_data = new_data_itr->second;

  new_data.dst_texture_array_index = texture_array_index;

  // Get SeparateMultiSamplesPass image
  auto const& rgba_tex = global_ctx_.getSeparateMultiSamplesPass()->getTexture(gpu_id);
  new_data.rgba_vk_image = reinterpret_cast<VkImage>(rgba_tex.getResourceHandle());

  // ID images
  new_data.id_vk_images.reserve(src_id_textures.size());
  for (auto const& tex : src_id_textures) {
    new_data.id_vk_images.push_back(reinterpret_cast<VkImage>(tex->getResourceHandle()));
  }
}

void VulkanTextureTransferContext::waitComplete() {
  vk_cmd_pool_.waitForPendingBuffers(gfx::kVulkanTextureTransferContextTimeout);
}

// During and RGBA or ID composite, when the src gpu is the same as the compositor gpu,
// skip Cuda and just copy the Texture2ds into the Texture2dArray
void VulkanTextureTransferContext::copyLocalTexturesToTextureArrays(
    SyncType sync_type,
    const SourceGpuData& src_gpu_data,
    const std::vector<VkImage>& dst_images,
    uint32_t array_layer) {
  RENDER_LOG_SCOPE();

  uint32_t num_textures = 0;
#if SKIP_LAYOUT_TRANSITIONS == 0
  if (sync_type == SyncType::kID) {
    auto& image_layout_mgr =
        static_cast<gfx::VulkanResourceManager*>(&dest_device_ctx_.getResourceManager())
            ->getImageLayoutManager();

    auto* cmd_buffer = vk_cmd_pool_.acquireBuffer();
    image_layout_mgr.transitionToLayout(src_gpu_data.id_vk_images,
                                        1,
                                        std::nullopt,
                                        gfx::ImageLayout::kTransferSrc,
                                        *cmd_buffer,
                                        std::nullopt,
                                        VK_PIPELINE_STAGE_TRANSFER_BIT);

    vk_cmd_pool_.submitBuffer(cmd_buffer);
    num_textures = src_gpu_data.id_vk_images.size();
  } else {
    num_textures = global_ctx_.getNumSamples();
  }
#endif
  CHECK_LE(num_textures, dst_images.size());

  VkImageCopy copy_region{};
  copy_region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  copy_region.srcSubresource.layerCount = 1;
  copy_region.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  copy_region.dstSubresource.baseArrayLayer = array_layer;
  copy_region.dstSubresource.layerCount = 1;
  copy_region.extent.width = width_;
  copy_region.extent.height = height_;
  copy_region.extent.depth = 1;

  for (uint32_t i = 0; i < num_textures; ++i) {
    auto* cmd_buffer = vk_cmd_pool_.acquireBuffer();
    auto vk_image = (sync_type == SyncType::kRGBA) ? src_gpu_data.rgba_vk_image
                                                   : src_gpu_data.id_vk_images[i];
    if (sync_type == SyncType::kRGBA) {
      global_ctx_.getSeparateMultiSamplesPass()->runPass(
          src_gpu_data.gpu_id,
          src_gpu_data.device_ctx.getCommandList(),
          SeparateMultiSamplesPass::SourceFramebuffer::kRender,
          SeparateMultiSamplesPass::OutputUsage::kTransferSrc,
          i,
          {},
          {});
    }

    vkCmdCopyImage(cmd_buffer->getHandle(),
                   vk_image,
                   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   dst_images[i],
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   1,
                   &copy_region);

    vk_cmd_pool_.submitBuffer(cmd_buffer);
  }
}

void VulkanTextureTransferContext::transitionSrcTextures(
    SourceGpuData& src_gpu_data,
    const std::vector<VkImage>& src_images,
    gfx::ImageLayout layout) {
  // Use source's executor command pool to transition
  auto& src_cmd_pool = src_gpu_data.device_ctx.getCommandPool(
      gfx::VulkanDeviceContext::CommandPoolSelector::kExecutor);
  auto& src_layout_mgr = static_cast<gfx::VulkanResourceManager*>(
                             &src_gpu_data.device_ctx.getResourceManager())
                             ->getImageLayoutManager();

  auto* cmd_buffer = src_cmd_pool.acquireBuffer();
  src_layout_mgr.transitionToLayout(src_images,
                                    1,
                                    std::nullopt,
                                    gfx::ImageLayout::kTransferSrc,
                                    *cmd_buffer,
                                    std::nullopt,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT);
  src_cmd_pool.submitBuffer(cmd_buffer);
}

void VulkanTextureTransferContext::copySrcImageToSrcBuffer(
    SourceGpuData& src_gpu_data,
    VkImage src_image,
    uint32_t layer_index,
    VkImageLayout src_layout,
    std::optional<VkSemaphore> wait_semaphore,
    const std::vector<VkSemaphore>& signal_semaphores) {
  VkBufferImageCopy copy_region = {};
  copy_region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  copy_region.imageSubresource.layerCount = 1;
  copy_region.imageSubresource.baseArrayLayer = layer_index;
  copy_region.imageExtent.width = width_;
  copy_region.imageExtent.height = height_;
  copy_region.imageExtent.depth = 1;

  auto& src_cmd_pool = src_gpu_data.device_ctx.getCommandPool(
      gfx::VulkanDeviceContext::CommandPoolSelector::kExecutor);
  auto* cmd_buffer = src_cmd_pool.acquireBuffer();

  vkCmdCopyImageToBuffer(cmd_buffer->getHandle(),
                         src_image,
                         src_layout,
                         src_gpu_data.peer_copy_vk_buffer,
                         1,
                         &copy_region);

  // We always need to signal a semaphore to trigger the peer to peer copy
  // with cuda, but we don't need to wait on the first copy loop iteration
  // so that semaphore is optional
  if (wait_semaphore) {
    static std::vector<VkPipelineStageFlags> wait_stages{VK_PIPELINE_STAGE_TRANSFER_BIT};
    src_cmd_pool.submitBuffer(cmd_buffer,
                              1,
                              &(wait_semaphore.value()),
                              wait_stages,
                              signal_semaphores.size(),
                              signal_semaphores.data());
  } else {
    src_cmd_pool.submitBuffer(
        cmd_buffer, 0, nullptr, {}, signal_semaphores.size(), signal_semaphores.data());
  }
}

void VulkanTextureTransferContext::copyDstBufferToDstImage(VkImage dst_image,
                                                           uint32_t dst_layer,
                                                           VkImageLayout dst_layout) {
  auto* cmd_buffer = vk_cmd_pool_.acquireBuffer();

  VkBufferImageCopy copy_region = {};
  copy_region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  copy_region.imageSubresource.layerCount = 1;
  copy_region.imageSubresource.baseArrayLayer = dst_layer;
  copy_region.imageExtent.width = width_;
  copy_region.imageExtent.height = height_;
  copy_region.imageExtent.depth = 1;

  vkCmdCopyBufferToImage(cmd_buffer->getHandle(),
                         peer_copy_dest_vk_buffer_,
                         dst_image,
                         dst_layout,
                         1,
                         &copy_region);

  // Wait for cuda to complete peer to peer copy, then signal when the local
  // buffer to image copy is done so the next peer to peer can begin
  static std::vector<VkPipelineStageFlags> wait_stages{VK_PIPELINE_STAGE_TRANSFER_BIT};
  vk_cmd_pool_.submitBuffer(cmd_buffer,
                            1,
                            &vk_cuda_done_semaphore_,
                            wait_stages,
                            1,
                            &vk_vulkan_done_semaphore_);
}

std::vector<VkImage> get_images_from_textures(
    const std::vector<gfx::resource_ptr<gfx::Texture2dArray>>& textures) {
  std::vector<VkImage> images;
  for (auto const& texture : textures) {
    images.push_back(reinterpret_cast<VkImage>(texture->getResourceHandle()));
  }
  return images;
}

// Param structs for Cuda external semaphore calls
// We don't need to set any values, just zero them out, so statics
// are fine
static CUDA_EXTERNAL_SEMAPHORE_WAIT_PARAMS cuda_wait_params = {};
static CUDA_EXTERNAL_SEMAPHORE_SIGNAL_PARAMS cuda_signal_params = {};

// RGBA or ID composite
// For local textures on the compositor gpu, use Vulkan to copy into place
// For other gpus loop over textures, for each texture:
// - use vulkan to copy image to buffer on source
// - use cuda to memcpy the buffer to an equivalent buffer on the dest (comp) gpu
// - use vulkan to copy buffer to image for compositing
void VulkanTextureTransferContext::copyTexturesFromDevice(
    GpuId source_gpu_id,
    SyncType sync_type,
    const std::vector<gfx::resource_ptr<gfx::Texture2dArray>>& dst_texture_arrays) {
  RENDER_LOG_SCOPE();
  auto src_data_itr = source_gpu_data_.find(source_gpu_id);
  CHECK(src_data_itr != source_gpu_data_.end());
  auto& src_gpu_data = src_data_itr->second;

  auto dst_vk_images = get_images_from_textures(dst_texture_arrays);
  auto dst_array_depth = dst_texture_arrays[0]->getDepth();

  // Wait on source gpu to finish
  // TODO: These need to be replaced with semaphores or barriers (or both)
  // when this changes revisit the first loop wait below
  if (sync_type == SyncType::kID) {
    // Ensure staging buffer has completed ID blit (this starts before RGBA/accum so
    // should return immediately)
    auto& staging = src_gpu_data.device_ctx.getStagingContext();
    staging.waitForCompletion();

    // Wait for RGBA / Accumulation transfers to complete
    vk_cmd_pool_.waitForPendingBuffers(gfx::kVulkanTextureTransferContextTimeout);
  }

#if PROFILE_TRANSFER
  auto clock_begin = timer_start();
#endif  // PROFILE_TRANSFER

  // Copy all ID textures or extract all image samples for RGBA
  auto num_textures = sync_type == SyncType::kID ? src_gpu_data.id_vk_images.size()
                                                 : global_ctx_.getNumSamples();
  CHECK_LE(num_textures, dst_texture_arrays.size());

  CudaStateGuard state_guard(dest_cuda_ctx_, dest_gpu_id_);

#if SKIP_LAYOUT_TRANSITIONS == 0
  auto& dest_layout_mgr =
      static_cast<gfx::VulkanResourceManager*>(&dest_device_ctx_.getResourceManager())
          ->getImageLayoutManager();
  {
    // Transition compositor texture arrays to transfer dst
    auto* cmd_buffer = vk_cmd_pool_.acquireBuffer();
    dest_layout_mgr.transitionToLayout(dst_vk_images,
                                       dst_array_depth,
                                       std::nullopt,
                                       gfx::ImageLayout::kTransferDst,
                                       *cmd_buffer,
                                       VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                       VK_PIPELINE_STAGE_TRANSFER_BIT);
    // We only need to set the semaphore if copying from a different gpu
    if (src_gpu_data.gpu_id == dest_gpu_id_) {
      vk_cmd_pool_.submitBuffer(cmd_buffer);
    } else {
      vk_cmd_pool_.submitBuffer(
          cmd_buffer, 0, nullptr, {}, 1, &vk_vulkan_done_semaphore_);
    }
  }
#endif

  // Do the copies
  // Source or dest context can be active for this call
  if (src_gpu_data.gpu_id == dest_gpu_id_) {
    copyLocalTexturesToTextureArrays(
        sync_type, src_gpu_data, dst_vk_images, src_gpu_data.dst_texture_array_index);
  } else {
#if SKIP_LAYOUT_TRANSITIONS == 0
    if (sync_type == SyncType::kID) {
      // transition the ID buffers
      // For RGBA SeparateMultiSamplesPass will handle this in the RenderPass
      transitionSrcTextures(
          src_gpu_data, src_gpu_data.id_vk_images, gfx::ImageLayout::kTransferSrc);
    }
#endif

    auto const& dst_memory = peer_copy_cuda_resources_;
    auto const& src_memory = src_gpu_data.peer_copy_cuda_resources;
    static std::vector<gfx::SemaphoreHandle> no_semaphores;
    std::vector<gfx::SemaphoreHandle> extract_wait_semaphore{
        reinterpret_cast<gfx::SemaphoreHandle>(
            src_gpu_data.vk_src_get_next_sample_semaphore)};
    for (size_t i = 0; i < num_textures; ++i) {
      // wait for previous copy to complete before starting src image to buffer copy
      if (i > 0) {
        CHECK_RENDER_CUDA_ERRORS(
            cuStreamWaitEvent(src_gpu_data.cuda_stream,
                              peer_copy_complete_event_,
                              0u),  // use CU_EVENT_WAIT_DEFAULT in cuda 11.1+
            src_gpu_data.gpu_id);
        CHECK_RENDER_CUDA_ERRORS(
            cuSignalExternalSemaphoresAsync(&src_gpu_data.cu_peer_copy_done_semaphore,
                                            &cuda_signal_params,
                                            1,
                                            src_gpu_data.cuda_stream),
            src_gpu_data.gpu_id);
      }

      // --- Source GPU ---
      // Copy the src texture to its intermediate buffer
      // Wait on previous peer-to-peer copy if not first loop iteration
      // Signal cuda when done so it can set the event on the source gpu
      std::vector<VkSemaphore> signal_semaphores{
          src_gpu_data.vk_src_begin_peer_copy_semaphore};
      VkImage src_vk_image{VK_NULL_HANDLE};
      if (sync_type == SyncType::kRGBA) {
        src_vk_image = src_gpu_data.rgba_vk_image;
        global_ctx_.getSeparateMultiSamplesPass()->runPass(
            src_gpu_data.gpu_id,
            src_gpu_data.device_ctx.getCommandList(),
            SeparateMultiSamplesPass::SourceFramebuffer::kRender,
            SeparateMultiSamplesPass::OutputUsage::kTransferSrc,
            i,
            i > 0 ? extract_wait_semaphore : no_semaphores,
            no_semaphores);

        // signal SeparateMultiSamplesPass to start next sample extraction
        if (i < (num_textures - 1)) {
          signal_semaphores.push_back(src_gpu_data.vk_src_get_next_sample_semaphore);
        }
      } else {
        src_vk_image = src_gpu_data.id_vk_images[i];
      }
      copySrcImageToSrcBuffer(
          src_gpu_data,
          src_vk_image,
          0,
          VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
          (i > 0) ? std::optional<VkSemaphore>(src_gpu_data.vk_peer_copy_done_semaphore)
                  : std::nullopt,
          signal_semaphores);

      // Wait for src image to copy to the buffer
      CHECK_RENDER_CUDA_ERRORS(
          cuWaitExternalSemaphoresAsync(&src_gpu_data.cu_src_begin_peer_copy_semaphore,
                                        &cuda_wait_params,
                                        1,
                                        src_gpu_data.cuda_stream),
          src_gpu_data.gpu_id);

      // Signal that the source image to buffer is complete so peer-to-peer can begin
      CHECK_RENDER_CUDA_ERRORS(
          cuEventRecord(src_gpu_data.src_begin_peer_copy_event, src_gpu_data.cuda_stream),
          src_gpu_data.gpu_id);

      // --- Destination GPU ---
      // Wait for source gpu image to buffer copy to complete on the destination stream
      CHECK_RENDER_CUDA_ERRORS(
          cuStreamWaitEvent(dest_cuda_stream_,
                            src_gpu_data.src_begin_peer_copy_event,
                            0u),  // use CU_EVENT_WAIT_DEFAULT in cuda 11.1+
          dest_gpu_id_);

      if (i >= SKIP_LAYOUT_TRANSITIONS) {
        // Also wait for vulkan to finish work on the destination GPU
        // This will either be the copyTextureToTextureArray from the previous
        // loop iteration, OR the initial layout transition
        // If skipping transitions we do not wait here on the first loop iteration
        CHECK_RENDER_CUDA_ERRORS(
            cuWaitExternalSemaphoresAsync(
                &cu_vulkan_done_semaphore_, &cuda_wait_params, 1, dest_cuda_stream_),
            dest_gpu_id_);
      }

      // Start the copy
      CHECK_RENDER_CUDA_ERRORS(
          cuMemcpyDtoDAsync(dst_memory.device_ptr,
                            src_memory.device_ptr,
                            std::min(src_memory.memory_size, dst_memory.memory_size),
                            dest_cuda_stream_),
          dest_gpu_id_);

      // Signal peer-to-peer event complete so the next source image to buffer copy can
      // begin
      CHECK_RENDER_CUDA_ERRORS(
          cuEventRecord(peer_copy_complete_event_, dest_cuda_stream_), dest_gpu_id_);

      // Signal Vulkan when done
      CHECK_RENDER_CUDA_ERRORS(
          cuSignalExternalSemaphoresAsync(
              &cu_cuda_done_semaphore_, &cuda_signal_params, 1, dest_cuda_stream_),
          dest_gpu_id_);

      // Copy the Buffer or Texture2d into the destination Texture2dArray
      // Signals Cuda when done
      copyDstBufferToDstImage(dst_vk_images[i],
                              src_gpu_data.dst_texture_array_index,
                              VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    }
  }

#if SKIP_LAYOUT_TRANSITIONS == 0
  {
    auto* cmd_buffer = vk_cmd_pool_.acquireBuffer();
    dest_layout_mgr.transitionToLayout(dst_vk_images,
                                       dst_texture_arrays[0]->getDepth(),
                                       std::nullopt,
                                       gfx::ImageLayout::kShaderReadOnly,
                                       *cmd_buffer,
                                       VK_PIPELINE_STAGE_TRANSFER_BIT,
                                       VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    vk_cmd_pool_.submitBuffer(cmd_buffer);
  }
#endif

#if PROFILE_TRANSFER
  vk_cmd_pool_->waitForPendingBuffers(gfx::kVulkanTextureTransferContextTimeout);

  std::cout << "[" << std::setw(4) << std::left << name_ << "] "
            << "Copying from gpu " << src_gpu_data.gpu_id << " to gpu " << dest_gpu_id_;

  auto const wall_time =
      timer_stop<std::chrono::steady_clock::time_point, std::chrono::microseconds>(
          clock_begin);
  std::cout << " - Textures (" << num_textures << ") transfer time: " << wall_time
            << std::endl;
#endif
}

// Accumulation composite
// Local textures are handled directly by compositor
// For other gpus loop over texture array layers, for each layer:
// - use vulkan to copy image layer to buffer on source
// - use cuda to memcpy the buffer to an equivalent buffer on the dest (comp) gpu
// - use vulkan to copy buffer to image layer for compositing into main accum image
void VulkanTextureTransferContext::copyTextureArrayFromDevice(
    GpuId src_gpu_id,
    const gfx::Texture2dArray& src_texture_array,
    const gfx::Texture2dArray& dst_texture_array,
    uint32_t num_layers_to_copy) {
  RENDER_LOG_SCOPE();

  CHECK_LE(src_texture_array.getWidth(), width_);
  CHECK_LE(src_texture_array.getHeight(), height_);
  CHECK_LE(num_layers_to_copy, src_texture_array.getDepth());
  CHECK_LE(num_layers_to_copy, dst_texture_array.getDepth());
  CHECK_EQ(src_texture_array.getPixelFormat(), dst_texture_array.getPixelFormat());

  // Get source gpu data
  auto src_data_itr = source_gpu_data_.find(src_gpu_id);
  CHECK(src_data_itr != source_gpu_data_.end());
  auto& src_gpu_data = src_data_itr->second;

  // Don't try and do a local copy, just use the src array directly for local
  // accumulation
  CHECK_NE(src_gpu_data.gpu_id, dest_gpu_id_)
      << "Attempting local device copy of accumulation TextureArray";

#if PROFILE_TRANSFER
  auto clock_begin = timer_start();
#endif  // PROFILE_TRANSFER

  auto const& dst_memory = peer_copy_cuda_resources_;
  auto const& src_memory = src_gpu_data.peer_copy_cuda_resources;

  auto src_image = reinterpret_cast<VkImage>(src_texture_array.getResourceHandle());
  auto dst_image = reinterpret_cast<VkImage>(dst_texture_array.getResourceHandle());

  CudaStateGuard state_guard(dest_cuda_ctx_, dest_gpu_id_);

  // Loop over each layer in the TextureArray
  // Copy the source layer into the source buffer using Vulkan
  // Copy the source buffer to the dest buffer using Cuda
  // Copy the dest buffer into the dest layer using Vulkan
  for (size_t i = 0; i < num_layers_to_copy; ++i) {
    if (i > 0) {
      // Wait for previous copy to complete before starting src image to buffer copy
      // Have the source stream wait on the event on the destination gpu, then
      // signal the vulkan semaphore on the source so it can start copying to
      // the buffer
      CHECK_RENDER_CUDA_ERRORS(
          cuStreamWaitEvent(src_gpu_data.cuda_stream,
                            peer_copy_complete_event_,
                            0u),  // use CU_EVENT_WAIT_DEFAULT in cuda 11.1+
          src_gpu_data.gpu_id);

      CHECK_RENDER_CUDA_ERRORS(
          cuSignalExternalSemaphoresAsync(&src_gpu_data.cu_peer_copy_done_semaphore,
                                          &cuda_signal_params,
                                          1,
                                          src_gpu_data.cuda_stream),
          src_gpu_data.gpu_id);
    }

    // --- Source GPU ---
    // Copy the src texture to its intermediate buffer
    // Wait on previous peer-to-peer copy if not first loop iteration
    // Signal cuda when done so it can set the event on the source gpu
    copySrcImageToSrcBuffer(
        src_gpu_data,
        src_image,
        i,
        VK_IMAGE_LAYOUT_GENERAL,
        (i > 0) ? std::optional<VkSemaphore>(src_gpu_data.vk_peer_copy_done_semaphore)
                : std::nullopt,
        {src_gpu_data.vk_src_begin_peer_copy_semaphore});

    // Wait for src image to copy to the buffer
    CHECK_RENDER_CUDA_ERRORS(
        cuWaitExternalSemaphoresAsync(&src_gpu_data.cu_src_begin_peer_copy_semaphore,
                                      &cuda_wait_params,
                                      1,
                                      src_gpu_data.cuda_stream),
        src_gpu_data.gpu_id);

    // Signal that the source image to buffer is complete so peer-to-peer can begin
    CHECK_RENDER_CUDA_ERRORS(
        cuEventRecord(src_gpu_data.src_begin_peer_copy_event, src_gpu_data.cuda_stream),
        src_gpu_data.gpu_id);

    // --- Destination GPU ---
    // Wait for source gpu image to buffer copy to complete on the destination stream
    CHECK_RENDER_CUDA_ERRORS(
        cuStreamWaitEvent(dest_cuda_stream_,
                          src_gpu_data.src_begin_peer_copy_event,
                          0u),  // use CU_EVENT_WAIT_DEFAULT in cuda 11.1+
        dest_gpu_id_);

    if (i > 0) {
      // Also wait for vulkan to copy the destination buffer to its final image target
      CHECK_RENDER_CUDA_ERRORS(
          cuWaitExternalSemaphoresAsync(
              &cu_vulkan_done_semaphore_, &cuda_wait_params, 1, dest_cuda_stream_),
          dest_gpu_id_);
    }

    // Start the peer-to-peer copy
    CHECK_RENDER_CUDA_ERRORS(
        cuMemcpyDtoDAsync(dst_memory.device_ptr,
                          src_memory.device_ptr,
                          std::min(src_memory.memory_size, dst_memory.memory_size),
                          dest_cuda_stream_),
        dest_gpu_id_);

    // Signal peer-to-peer event complete so the next source image to buffer copy can
    // begin
    CHECK_RENDER_CUDA_ERRORS(cuEventRecord(peer_copy_complete_event_, dest_cuda_stream_),
                             dest_gpu_id_);

    // Signal Vulkan on the destination when peer-to-peer is done so it can copy to the
    // final image
    CHECK_RENDER_CUDA_ERRORS(
        cuSignalExternalSemaphoresAsync(
            &cu_cuda_done_semaphore_, &cuda_signal_params, 1, dest_cuda_stream_),
        dest_gpu_id_);

    // Copy the Buffer or Texture2d into the destination Texture2dArray
    // Signals Cuda when done
    copyDstBufferToDstImage(dst_image, i, VK_IMAGE_LAYOUT_GENERAL);
  }

#if PROFILE_TRANSFER
  vk_cmd_pool_->waitForPendingBuffers(gfx::kVulkanTextureTransferContextTimeout);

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
