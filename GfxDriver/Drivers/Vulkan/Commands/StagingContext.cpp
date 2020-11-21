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
  CHECK(is_color_pixel_format(texture_pixel_format))
      << "getPixels does not support non-color formats";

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
      << "getPixels does not support non-color formats";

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
  // create info
  VkImageCreateInfo image_info = {};
  image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  image_info.imageType = VK_IMAGE_TYPE_2D;
  image_info.extent.width = width;
  image_info.extent.height = height;
  image_info.extent.depth = 1;
  image_info.arrayLayers = layer_count;
  image_info.format = device_context_.pixelFormatToVkFormat(pixel_format);
  image_info.samples = VK_SAMPLE_COUNT_1_BIT;
  image_info.flags = 0;
  image_info.mipLevels = 1;
  image_info.tiling = VK_IMAGE_TILING_LINEAR;
  image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  image_info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;

  auto vk_device = device_context_.getHandle();
  auto& image_layout_mgr =
      static_cast<VulkanResourceManager*>(&device_context_.getResourceManager())
          ->getImageLayoutManager();

  VkImage dest_image = VK_NULL_HANDLE;
  VkDeviceMemory vk_device_memory = VK_NULL_HANDLE;
  ScopeGuard destroy_image([&] {
    if (dest_image != VK_NULL_HANDLE) {
      image_layout_mgr.remove(dest_image);
      vkDestroyImage(vk_device, dest_image, nullptr);
    }
    if (vk_device_memory != VK_NULL_HANDLE) {
      device_context_.getMemoryManager().rawFree(vk_device_memory);
    }
  });

  // Create the image
  // TODO(scb): Lazily allocated and sized persistent image
  auto result = vkCreateImage(vk_device, &image_info, nullptr, &dest_image);
  CHECK_VKRESULT(result, "Creating dest image");

  // Create memory to back up the image
  // memory requirements
  VkMemoryRequirements mem_requirements = {};
  vkGetImageMemoryRequirements(
      device_context_.getHandle(), dest_image, &mem_requirements);

  // allocate memory
  result = device_context_.getMemoryManager().rawAlloc(
      mem_requirements,
      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
      false,  // no export
      &vk_device_memory);
  CHECK_VKRESULT(result, "allocating image memory");

  // bind memory to image
  CHECK_VKRESULT(vkBindImageMemory(vk_device, dest_image, vk_device_memory, 0),
                 "binding image memory");
  image_layout_mgr.addOrSetLayout(dest_image, ImageLayout::kUndefined);

  auto* cmd_buffer = beginCommandRecording(SubmitQueue::kTransfer);

  VkImageSubresourceRange subresource_range{
      VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, layer_count};

  image_layout_mgr.transitionToLayout(src_image,
                                      ImageLayout::kTransferSrc,
                                      *cmd_buffer,
                                      VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                      VK_PIPELINE_STAGE_TRANSFER_BIT,
                                      subresource_range);

  // Transition destination image to transfer destination layout
  image_layout_mgr.transitionToLayout(dest_image,
                                      ImageLayout::kTransferDst,
                                      *cmd_buffer,
                                      VK_PIPELINE_STAGE_TRANSFER_BIT,
                                      VK_PIPELINE_STAGE_TRANSFER_BIT,
                                      subresource_range);

  // Copy source image to host mappable destination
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
                 dest_image,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                 1,
                 &copy_region);

  // Transition destination image to general layout, required for mapping
  image_layout_mgr.transitionToLayout(dest_image,
                                      ImageLayout::kMapRead,
                                      *cmd_buffer,
                                      VK_PIPELINE_STAGE_TRANSFER_BIT,
                                      VK_PIPELINE_STAGE_TRANSFER_BIT,
                                      subresource_range);

  // Make it so!
  submitCommandSequence(cmd_buffer, SubmitQueue::kTransfer, kCommandSequenceTimeout);

  // Get layout of the image (including row pitch)
  VkImageSubresource sub_resource{};
  sub_resource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  VkSubresourceLayout sub_resource_layout;

  vkGetImageSubresourceLayout(vk_device, dest_image, &sub_resource, &sub_resource_layout);

  // Map image memory so we can start copying from it
  {
    std::byte* src_data = nullptr;
    CHECK_VKRESULT(
        vkMapMemory(vk_device, vk_device_memory, 0, VK_WHOLE_SIZE, 0, (void**)&src_data),
        "mapping StagingContext image");
    RUNTIME_EX_ASSERT(src_data != nullptr, "Error mapping image memory after readback");

    // skip any initial offset
    src_data += sub_resource_layout.offset;

    ScopeGuard unmap_guard = [&] { vkUnmapMemory(vk_device, vk_device_memory); };

    uint32_t data_size = pixelFormatDataSize(pixel_format);
    uint32_t dest_row_size = width * data_size;
    auto src_row_pitch = sub_resource_layout.rowPitch;
    int32_t dest_row_pitch;
    if (invert_y) {
      dest_row_pitch = -dest_row_size;
    } else {
      dest_row_pitch = dest_row_size;
    }

    for (uint32_t layer = 0; layer < layer_count; layer++) {
      std::byte* layer_src_data = src_data + (layer * sub_resource_layout.depthPitch);
      std::byte* layer_pixel_data = pixel_data + (layer * width * height * data_size);

      std::byte* dest_data;
      if (invert_y) {
        dest_data = layer_pixel_data + (dest_row_size * (height - 1));
      } else {
        dest_data = layer_pixel_data;
      }

      for (uint32_t y = 0; y < height;
           y++, dest_data += dest_row_pitch, layer_src_data += src_row_pitch) {
        std::memcpy(dest_data, layer_src_data, dest_row_size);
      }
    }
    // ScopeGuard will Unmap the memory, which serves as a memory barrier
  }
  // ScopeGuard will free memory and destroy the image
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
      VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, layer_count};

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
      VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, layer_count};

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
  submitCommandSequence(cmd_buffer, SubmitQueue::kTransfer);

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
    waitForCommandSequence(cmd_buffer, kCommandSequenceTimeout);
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
                                                   BufferAccessType::kHostVisibleCached,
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
      cmd_buffer = graphics_command_pool_->acquireCommandBuffer(*graphics_queue_);
      break;
    case SubmitQueue::kTransfer:
      cmd_buffer = transfer_command_pool_->acquireCommandBuffer(*transfer_queue_);
      break;
  }
  cmd_buffer->beginRecording();
  return cmd_buffer;
}

void StagingContext::submitCommandSequence(VulkanCommandBuffer* cmd_buffer,
                                           const SubmitQueue submit_queue,
                                           const uint64_t timeout_in_ms) {
  cmd_buffer->endRecordingAndSubmit();
  if (timeout_in_ms) {
    waitForCommandSequence(cmd_buffer, timeout_in_ms);
  }
}

void StagingContext::waitForCommandSequence(VulkanCommandBuffer* cmd_buffer,
                                            const uint64_t timeout_in_ms) {
  if (!cmd_buffer->waitForCompletion(timeout_in_ms)) {
    // TODO(scb): is this sufficient? Need a test that hangs (loop in shader?)
    cmd_buffer->getOwningPool().releaseCommandBuffer(cmd_buffer);
    THROW_RUNTIME_EX("Staging context command buffer timeout");
  }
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
