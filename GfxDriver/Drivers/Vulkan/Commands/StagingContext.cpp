#include "GfxDriver/Drivers/Vulkan/Commands/StagingContext.h"

#include "GfxDriver/Drivers/Vulkan/Resources/ImageLayoutManager.h"
#include "GfxDriver/Drivers/Vulkan/Resources/Utils.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanBaseBuffer.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanPixelBuffer2d.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanResourceManager.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2d.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanMemoryMgr.h"
#include "GfxDriver/Drivers/Vulkan/VulkanPhysicalDevice.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
#include "Shared/scope.h"

// use graphics queue for everything until we have inter-queue synchronization
// @TODO (scb/se) implement inter-queue synchronization
#define USE_TRANSFER_QUEUE_IF_AVAILABLE 0

namespace gfx {

StagingContext::StagingContext(VulkanDeviceContext& device_context)
    : device_context_{device_context} {
  graphics_command_pool_ = std::make_unique<VulkanCommandPool>(device_context_);
  graphics_command_pool_->createPool(
      (uint32_t)device_context_.getPhysicalDevice().getQueueFamilyIndices().graphics);
  graphics_queue_ = &device_context.getGraphicsQueue();

  transfer_command_pool_ = std::make_unique<VulkanCommandPool>(device_context_);
#if USE_TRANSFER_QUEUE_IF_AVAILABLE
  transfer_queue_ = device_context.getTransferQueue();
#else
  transfer_queue_ = nullptr;
#endif
  if (transfer_queue_) {
    transfer_command_pool_->createPool(
        (uint32_t)device_context_.getPhysicalDevice().getQueueFamilyIndices().transfer);
  } else {
    transfer_command_pool_->createPool(
        (uint32_t)device_context_.getPhysicalDevice().getQueueFamilyIndices().graphics);
    transfer_queue_ = graphics_queue_;
  }
}

StagingContext::~StagingContext() {
  graphics_command_pool_->destroyPool();
  graphics_command_pool_ = nullptr;
  transfer_command_pool_->destroyPool();
  transfer_command_pool_ = nullptr;
  if (staging_buffer_) {
    device_context_.getResourceManager().destroyBaseBuffer(std::move(staging_buffer_));
  }
}

constexpr static uint64_t kCommandSequenceTimeout = 1000;

void StagingContext::getPixels(const VulkanTexture2d& texture,
                               const uint32_t width,
                               const uint32_t height,
                               const PixelFormat pixel_format,
                               std::byte* pixel_data,
                               const uint64_t pixel_data_size,
                               bool invert_y) {
  CHECK(pixel_data);
  CHECK_EQ(texture.getNumSamples(), 1u)
      << "Texture readback unsupported for multi-sampled images";
  auto texture_width = texture.getWidth();
  auto texture_height = texture.getHeight();
  auto texture_pixel_format = texture.getPixelFormat();

  // pixel format must match
  CHECK_EQ(pixel_format, texture_pixel_format);

  // dimensions requested can be smaller than the texture
  // we only fetch the requested dimensions to the staging image
  CHECK_LE(width, texture_width);
  CHECK_LE(height, texture_height);

  // validate size
  CHECK_EQ(pixel_data_size, width * height * pixelFormatDataSize(pixel_format));

  getPixels(texture.getImage(),
            width,
            height,
            1,
            pixel_format,
            pixel_data,
            pixel_data_size,
            invert_y);
}

void StagingContext::getPixels(const VulkanTexture2dArray& texture_array,
                               const uint32_t width,
                               const uint32_t height,
                               const uint32_t depth,
                               const PixelFormat pixel_format,
                               std::byte* pixel_data,
                               const uint64_t pixel_data_size,
                               bool invert_y) {
  CHECK(pixel_data);
  CHECK_EQ(texture_array.getNumSamples(), 1u)
      << "Texture readback unsupported for multi-sampled images";
  auto texture_width = texture_array.getWidth();
  auto texture_height = texture_array.getHeight();
  auto texture_depth = texture_array.getDepth();
  auto texture_pixel_format = texture_array.getPixelFormat();
  CHECK(is_color_pixel_format(texture_pixel_format))
      << "getPixels does not support non-color formats from texture arrays";

  // pixel format must match
  CHECK_EQ(pixel_format, texture_pixel_format);

  // dimensions requested can be smaller than the texture
  // we only fetch the requested dimensions to the staging image
  CHECK_LE(width, texture_width);
  CHECK_LE(height, texture_height);
  CHECK_LE(depth, texture_depth);

  // validate size
  CHECK_EQ(pixel_data_size, width * height * depth * pixelFormatDataSize(pixel_format));

  getPixels(texture_array.getImage(),
            width,
            height,
            depth,
            pixel_format,
            pixel_data,
            pixel_data_size,
            invert_y);
}

void StagingContext::getPixels(VkImage src_image,
                               const uint32_t width,
                               const uint32_t height,
                               const uint32_t layer_count,
                               const PixelFormat pixel_format,
                               std::byte* pixel_data,
                               const uint64_t pixel_data_size,
                               const bool invert_y) {
  auto& resource_mgr = device_context_.getResourceManager();
  auto& image_layout_mgr =
      static_cast<VulkanResourceManager*>(&resource_mgr)->getImageLayoutManager();

  // create temp buffer
  auto temp_buffer = resource_mgr.createBaseBuffer("Staging Context getPixels Temp",
                                                   {BufferType::kPixelBuffer,
                                                    pixel_data_size,
                                                    BufferUsageBits::kTransferDestBit,
                                                    BufferAccessType::kHostVisibleCached,
                                                    BufferAccessFreq::kDynamic});

  // destroy buffer on exit
  ScopeGuard destroy_temp_buffer = [&]() {
    resource_mgr.destroyBaseBuffer(std::move(temp_buffer));
  };

  // start recording
  auto* cmd_buffer = beginCommandRecording(SubmitQueue::kTransfer);

  // transition source image to Transfer Source
  auto image_aspect = pixel_format_to_vk_image_aspect_flags(pixel_format);
  VkImageSubresourceRange subresource_range{image_aspect, 0, 1, 0, layer_count};
  image_layout_mgr.transitionToLayout(src_image,
                                      ImageLayout::kTransferSrc,
                                      *cmd_buffer,
                                      VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                      VK_PIPELINE_STAGE_TRANSFER_BIT,
                                      subresource_range);

  // the region to copy
  VkBufferImageCopy copy_region{};
  // If the image is depth+stencil, we can only copy one aspect at a time. Currently only
  // depth is supported so mask off the stencil bit
  copy_region.imageSubresource.aspectMask = image_aspect & (~VK_IMAGE_ASPECT_STENCIL_BIT);
  copy_region.imageSubresource.layerCount = layer_count;
  copy_region.imageExtent.width = width;
  copy_region.imageExtent.height = height;
  copy_region.imageExtent.depth = 1;

  // copy to buffer
  auto vk_temp_buffer = reinterpret_cast<VkBuffer>(temp_buffer->getResourceHandle());
  vkCmdCopyImageToBuffer(cmd_buffer->getHandle(),
                         src_image,
                         VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                         vk_temp_buffer,
                         1,
                         &copy_region);

  // end recording, submit and wait
  submitCommandSequence(cmd_buffer, SubmitQueue::kTransfer, kCommandSequenceTimeout);

  if (invert_y) {
    // extract to a temp CPU buffer
    std::vector<std::byte> temp_pixel_data(pixel_data_size);
    temp_buffer->getData(temp_pixel_data.data(), pixel_data_size);

    // copy to the output, inverting y
    const uint32_t row_data_size = width * pixelFormatDataSize(pixel_format);
    const uint32_t layer_data_size = row_data_size * height;
    for (uint32_t l = 0; l < layer_count; l++) {
      std::byte* src_layer = temp_pixel_data.data() + (layer_data_size * l);
      std::byte* dst_layer = pixel_data + (layer_data_size * l);
      for (uint32_t y = 0, inv_y = height - 1; y < height; y++, inv_y--) {
        std::byte* src_row = src_layer + (row_data_size * y);
        std::byte* dst_row = dst_layer + (row_data_size * inv_y);
        std::memcpy(dst_row, src_row, row_data_size);
      }
    }
  } else {
    // extract the image data directly from the temp buffer
    temp_buffer->getData(pixel_data, pixel_data_size);
  }
}

void StagingContext::copyOrResolvePixels(const VulkanTexture2d& src_texture,
                                         const VulkanTexture2d& dst_texture,
                                         const uint32_t width,
                                         const uint32_t height,
                                         const PixelFormat pixel_format) {
  auto src_image = src_texture.getImage();
  auto dst_image = dst_texture.getImage();

  static constexpr uint32_t layer_count = 1;

  VkImageSubresourceRange subresource_range{
      pixel_format_to_vk_image_aspect_flags(pixel_format), 0, 1, 0, layer_count};

  auto* cmd_buffer = beginCommandRecording(SubmitQueue::kGraphics);

  auto& image_layout_mgr =
      static_cast<VulkanResourceManager*>(&device_context_.getResourceManager())
          ->getImageLayoutManager();

  // transition source image to "transfer-source"
  image_layout_mgr.transitionToLayout(src_image,
                                      ImageLayout::kTransferSrc,
                                      *cmd_buffer,
                                      VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                      VK_PIPELINE_STAGE_TRANSFER_BIT,
                                      subresource_range);

  // Transition destination image to "transfer-destination"
  image_layout_mgr.transitionToLayout(dst_image,
                                      ImageLayout::kTransferDst,
                                      *cmd_buffer,
                                      VK_PIPELINE_STAGE_TRANSFER_BIT,
                                      VK_PIPELINE_STAGE_TRANSFER_BIT,
                                      subresource_range);

  if (src_texture.getNumSamples() != 1) {
    VkImageResolve resolve_region{};
    resolve_region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    resolve_region.srcSubresource.layerCount = layer_count;
    resolve_region.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    resolve_region.dstSubresource.layerCount = layer_count;
    resolve_region.extent.width = width;
    resolve_region.extent.height = height;
    resolve_region.extent.depth = 1;

    vkCmdResolveImage(cmd_buffer->getHandle(),
                      src_image,
                      VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                      dst_image,
                      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                      1,
                      &resolve_region);
  } else {
    VkImageCopy copy_region{};
    copy_region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy_region.srcSubresource.layerCount = layer_count;
    copy_region.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy_region.dstSubresource.layerCount = layer_count;
    copy_region.extent.width = width;
    copy_region.extent.height = height;
    copy_region.extent.depth = 1;

    vkCmdCopyImage(cmd_buffer->getHandle(),
                   src_image,
                   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   dst_image,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   1,
                   &copy_region);
  }

  // Make it so!
  submitCommandSequence(cmd_buffer, SubmitQueue::kGraphics, kCommandSequenceTimeout);
}

void StagingContext::copyTextureToPixelBufferStart(const VulkanTexture2d& texture,
                                                   PixelBuffer2d& pbo,
                                                   const uint32_t width,
                                                   const uint32_t height) {
  auto image = texture.getImage();
  auto buffer = reinterpret_cast<VkBuffer>(pbo.getResourceHandle());

  static constexpr uint32_t layer_count = 1;

  VkImageSubresourceRange subresource_range{
      pixel_format_to_vk_image_aspect_flags(texture.getPixelFormat()),
      0,
      1,
      0,
      layer_count};

  auto* cmd_buffer = beginCommandRecording(SubmitQueue::kTransfer);

  auto& image_layout_mgr =
      static_cast<VulkanResourceManager*>(&device_context_.getResourceManager())
          ->getImageLayoutManager();

  // transition source image to "transfer-source"
  image_layout_mgr.transitionToLayout(image,
                                      ImageLayout::kTransferSrc,
                                      *cmd_buffer,
                                      VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                      VK_PIPELINE_STAGE_TRANSFER_BIT,
                                      subresource_range);

  VkBufferImageCopy copy_region{};
  copy_region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  copy_region.imageSubresource.layerCount = layer_count;
  copy_region.imageExtent.width = width;
  copy_region.imageExtent.height = height;
  copy_region.imageExtent.depth = 1;

  vkCmdCopyImageToBuffer(cmd_buffer->getHandle(),
                         image,
                         VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                         buffer,
                         1,
                         &copy_region);

  // submit but do not wait
  submitCommandSequence(cmd_buffer, SubmitQueue::kTransfer, kCommandSequenceTimeout);

  // store the command buffer handle in the PBO
  auto& vk_pbo = static_cast<VulkanPixelBuffer2d&>(pbo);
  vk_pbo.setCommandBuffer(cmd_buffer);
}

void StagingContext::copyTextureToPixelBufferFinish(PixelBuffer2d& pbo) {
  // get the command buffer handle from the PBO
  auto& vk_pbo = static_cast<VulkanPixelBuffer2d&>(pbo);
  auto* cmd_buffer = vk_pbo.releaseCommandBuffer();
  if (cmd_buffer) {
    // ensure the command sequence has completed
    waitForCommandSequence(cmd_buffer, SubmitQueue::kTransfer, kCommandSequenceTimeout);
  }
}

Buffer* StagingContext::acquireStagingBuffer(uint64_t size) {
  // TODO(scb): Persistent staging buffers
  // For now we just create and destroy the staging buffer and device memory
  // but this is slow
  CHECK(staging_buffer_ == nullptr);
  auto& resource_mgr = device_context_.getResourceManager();
  // we require a host visible coherent buffer for staging purposes
  staging_buffer_ = resource_mgr.createBaseBuffer("Source staging buffer",
                                                  {BufferType::kUnspecified,
                                                   size,
                                                   BufferUsageBits::kTransferSrcBit,
                                                   BufferAccessType::kHostVisible,
                                                   BufferAccessFreq::kDynamic});
  return staging_buffer_.get();
}

void StagingContext::releaseStagingBuffer(Buffer* dest_buffer) {
  CHECK(staging_buffer_);
  ScopeGuard destroy_staging_buffer = [&] {
    device_context_.getResourceManager().destroyBaseBuffer(std::move(staging_buffer_));
  };
  if (dest_buffer != nullptr) {
    CHECK(buffer_access_type_to_memory_properties_bits(dest_buffer->getAccessType()) &
          VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    auto src_vk_buffer = reinterpret_cast<VkBuffer>(staging_buffer_->getResourceHandle());
    auto dest_vk_buffer = reinterpret_cast<VkBuffer>(dest_buffer->getResourceHandle());
    auto src_size = staging_buffer_->getNumBytes();
    // Ensure target buffer is large enough
    RUNTIME_EX_ASSERT(dest_buffer->getNumBytes() >= src_size,
                      "Unable to copy staging buffer of " + std::to_string(src_size) +
                          " bytes to device buffer, target buffer is only " +
                          std::to_string(dest_buffer->getNumBytes()) + " bytes");
    copyBuffer(src_vk_buffer, dest_vk_buffer, src_size);
  }
}

void StagingContext::releaseStagingBuffer(Texture2d* dest_texture) {
  ScopeGuard destroy_staging_buffer = [&] {
    device_context_.getResourceManager().destroyBaseBuffer(std::move(staging_buffer_));
  };

  if (dest_texture != nullptr) {
    // Ensure image and buffer sizes match
    auto src_size = staging_buffer_->getNumBytes();
    size_t dest_size = dest_texture->getWidth() * dest_texture->getHeight() *
                       pixelFormatDataSize(dest_texture->getPixelFormat());
    // Ensure target buffer is large enough
    RUNTIME_EX_ASSERT(dest_size >= src_size,
                      "Unable to copy staging buffer of " + std::to_string(src_size) +
                          " bytes to device buffer, target buffer is only " +
                          std::to_string(dest_size) + " bytes");

    auto* vk_dest_texture = static_cast<VulkanTexture2d*>(dest_texture);
    releaseStagingBuffer(vk_dest_texture->getImage(),
                         dest_texture->getWidth(),
                         dest_texture->getHeight(),
                         1);
  }
}

void StagingContext::releaseStagingBuffer(Texture2dArray* dest_texture_array) {
  ScopeGuard destroy_staging_buffer = [&] {
    device_context_.getResourceManager().destroyBaseBuffer(std::move(staging_buffer_));
  };

  if (dest_texture_array != nullptr) {
    // Ensure image and buffer sizes match
    auto src_size = staging_buffer_->getNumBytes();
    size_t dest_size = dest_texture_array->getWidth() * dest_texture_array->getHeight() *
                       dest_texture_array->getDepth() *
                       pixelFormatDataSize(dest_texture_array->getPixelFormat());
    // Ensure target buffer is large enough
    RUNTIME_EX_ASSERT(dest_size >= src_size,
                      "Unable to copy staging buffer of " + std::to_string(src_size) +
                          " bytes to device buffer, target buffer is only " +
                          std::to_string(dest_size) + " bytes");

    auto* vk_dest_texture_array = static_cast<VulkanTexture2dArray*>(dest_texture_array);
    releaseStagingBuffer(vk_dest_texture_array->getImage(),
                         dest_texture_array->getWidth(),
                         dest_texture_array->getHeight(),
                         dest_texture_array->getDepth());
  }
}

void StagingContext::releaseStagingBuffer(VkImage image,
                                          const uint32_t width,
                                          const uint32_t height,
                                          const uint32_t layer_count) {
  auto* cmd_buffer = beginCommandRecording(SubmitQueue::kTransfer);

  VkImageSubresourceRange subresource_range{
      VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, layer_count};

  auto& image_layout_mgr =
      static_cast<VulkanResourceManager*>(&device_context_.getResourceManager())
          ->getImageLayoutManager();

  // transition image to transfer-destination
  image_layout_mgr.transitionToLayout(image,
                                      ImageLayout::kTransferDst,
                                      *cmd_buffer,
                                      VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                      VK_PIPELINE_STAGE_TRANSFER_BIT,
                                      subresource_range);

  VkBufferImageCopy copy_region = {};

  copy_region.bufferOffset = 0;
  copy_region.bufferRowLength = 0;
  copy_region.bufferImageHeight = 0;

  copy_region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  copy_region.imageSubresource.mipLevel = 0;
  copy_region.imageSubresource.baseArrayLayer = 0;
  copy_region.imageSubresource.layerCount = layer_count;

  copy_region.imageOffset = {0, 0, 0};
  copy_region.imageExtent = {width, height, 1};

  auto src_vk_buffer = reinterpret_cast<VkBuffer>(staging_buffer_->getResourceHandle());
  vkCmdCopyBufferToImage(cmd_buffer->getHandle(),
                         src_vk_buffer,
                         image,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                         1,
                         &copy_region);

  // Transition to "shader read only" layout which is required for any read usage
  // of the image (and the only logical layout to transition to)
  image_layout_mgr.transitionToLayout(image,
                                      ImageLayout::kShaderReadOnly,
                                      *cmd_buffer,
                                      VK_PIPELINE_STAGE_TRANSFER_BIT,
                                      VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                      subresource_range);

  // submit and wait
  submitCommandSequence(cmd_buffer, SubmitQueue::kTransfer, kCommandSequenceTimeout);
}

VulkanCommandBuffer* StagingContext::beginCommandRecording(
    const SubmitQueue submit_queue) {
  gfx::VulkanCommandBuffer* cmd_buffer = nullptr;
  switch (submit_queue) {
    case SubmitQueue::kGraphics:
      cmd_buffer = graphics_command_pool_->acquireBuffer(*graphics_queue_);
      break;
    case SubmitQueue::kTransfer:
      cmd_buffer = transfer_command_pool_->acquireBuffer(*transfer_queue_);
      break;
  }
  return cmd_buffer;
}

void StagingContext::submitCommandSequence(VulkanCommandBuffer* cmd_buffer,
                                           const SubmitQueue submit_queue,
                                           const uint64_t timeout_in_ms) {
  VulkanCommandPool& pool_to_use = submit_queue == SubmitQueue::kGraphics
                                       ? *graphics_command_pool_
                                       : *transfer_command_pool_;
  pool_to_use.submitBuffer(cmd_buffer);
  if (timeout_in_ms) {
    bool result = pool_to_use.waitForPendingBuffers(timeout_in_ms);
    RUNTIME_EX_ASSERT(result, "Staging context command buffer timeout");
  }
}

void StagingContext::waitForCommandSequence(VulkanCommandBuffer* cmd_buffer,
                                            SubmitQueue submit_queue,
                                            const uint64_t timeout_in_ms) {
  VulkanCommandPool& pool_to_use = submit_queue == SubmitQueue::kGraphics
                                       ? *graphics_command_pool_
                                       : *transfer_command_pool_;
  bool result = pool_to_use.waitForPendingBuffers(timeout_in_ms);
  RUNTIME_EX_ASSERT(result, "Staging context command buffer timeout");
}

void StagingContext::copyBuffer(VkBuffer src_buffer,
                                VkBuffer dest_buffer,
                                VkDeviceSize size) {
  auto* cmd_buffer = beginCommandRecording(SubmitQueue::kTransfer);

  VkBufferCopy copy_region = {};
  copy_region.srcOffset = 0;  // optional
  copy_region.dstOffset = 0;  // optional
  copy_region.size = size;

  vkCmdCopyBuffer(cmd_buffer->getHandle(), src_buffer, dest_buffer, 1, &copy_region);

  // TODO(scb): memory barrier or semaphore instead of Fence?
  // TODO(scb): configurable timeout?

  submitCommandSequence(cmd_buffer, SubmitQueue::kTransfer, kCommandSequenceTimeout);
}

}  // namespace gfx
