#include "GfxDriver/Drivers/Vulkan/Commands/StagingContext.h"

#include "GfxDriver/Drivers/Vulkan/Resources/Utils.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanBaseBuffer.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanResourceManager.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2d.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanMemoryMgr.h"
#include "GfxDriver/Drivers/Vulkan/VulkanPhysicalDevice.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
#include "Shared/scope.h"

namespace gfx {

StagingContext::StagingContext(VulkanDeviceContext& device_context)
    : device_context_{device_context} {
  command_pool_ = std::make_unique<VulkanCommandPool>(device_context_);
  // TODO: Make transfer queue presence robust in DeviceContext and use it
  // NOTE: using transfer queue will already work on discreet GPUs (which have a transfer
  // queue), but igpu only has the graphics queue
  command_pool_->createPool(
      (uint32_t)device_context_.getPhysicalDevice().getQueueFamilyIndices().graphics);
}

StagingContext::~StagingContext() {
  command_pool_->destroyPool();
  command_pool_ = nullptr;
  if (staging_buffer_) {
    device_context_.getResourceManager().destroyBaseBuffer(std::move(staging_buffer_));
  }
}

static void insertImageMemoryBarrier(VkCommandBuffer cmd_buffer,
                                     VkImage image,
                                     VkAccessFlags src_access_mask,
                                     VkAccessFlags dst_access_mask,
                                     VkImageLayout old_image_layout,
                                     VkImageLayout new_image_layout,
                                     VkPipelineStageFlags src_stage_mask,
                                     VkPipelineStageFlags dst_stage_mask,
                                     VkImageSubresourceRange subresource_range) {
  VkImageMemoryBarrier barrier = {};
  barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  barrier.srcAccessMask = src_access_mask;
  barrier.dstAccessMask = dst_access_mask;
  barrier.oldLayout = old_image_layout;
  barrier.newLayout = new_image_layout;
  barrier.image = image;
  barrier.subresourceRange = subresource_range;

  vkCmdPipelineBarrier(
      cmd_buffer, src_stage_mask, dst_stage_mask, 0, 0, nullptr, 0, nullptr, 1, &barrier);
}

void StagingContext::getPixelsFromTexture2d(const VulkanTexture2d& texture,
                                            std::byte* pixels,
                                            bool invert_y) {
  CHECK(pixels);
  CHECK_EQ(texture.getNumSamples(), 1u)
      << "Texture readback unsupported for multi-sampled images";
  auto width = texture.getWidth();
  auto height = texture.getHeight();
  auto pixel_format = texture.getPixelFormat();
  CHECK(is_color_pixel_format(pixel_format))
      << "getPixelsFromTexture2d does not support non-color formats";

  // create info
  VkImageCreateInfo image_info = {};
  image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  image_info.imageType = VK_IMAGE_TYPE_2D;
  image_info.extent.width = width;
  image_info.extent.height = height;
  image_info.extent.depth = 1;
  image_info.arrayLayers = 1;
  image_info.format = pixel_format_to_vk_format(pixel_format);
  image_info.samples = VK_SAMPLE_COUNT_1_BIT;
  image_info.flags = 0;
  image_info.mipLevels = 1;
  image_info.tiling = VK_IMAGE_TILING_LINEAR;
  image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  image_info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;

  auto vk_device = device_context_.getHandle();
  VkImage dest_image = VK_NULL_HANDLE;
  VkDeviceMemory vk_device_memory = VK_NULL_HANDLE;
  ScopeGuard destroy_image([&] {
    if (dest_image != VK_NULL_HANDLE) {
      vkDestroyImage(vk_device, dest_image, nullptr);
    }
    if (vk_device_memory != VK_NULL_HANDLE) {
      device_context_.getMemoryManager().free(vk_device_memory);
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
  result = device_context_.getMemoryManager().alloc(
      mem_requirements,
      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
      false,  // enable export
      &vk_device_memory);
  CHECK_VKRESULT(result, "allocating image memory");

  // bind memory to image
  CHECK_VKRESULT(vkBindImageMemory(vk_device, dest_image, vk_device_memory, 0),
                 "binding image memory");

  auto* cmd_buffer = beginCommandRecording();
  auto vk_commands = cmd_buffer->getHandle();

  // Transition source image to transfer src layout. This assumes source image is
  // in COLOR_ATTACHMENT_OPTIMAL layout
  // TODO(scb): Use EndRenderPass finalLayout implicit layout transition to ensure
  // this happens automatically, then make this barrier optional
  insertImageMemoryBarrier(
      vk_commands,
      texture.getImage(),
      VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
      VK_ACCESS_TRANSFER_READ_BIT,
      VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
      VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
      VK_PIPELINE_STAGE_TRANSFER_BIT,
      VkImageSubresourceRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1});

  // Transition destination image to transfer destination layout
  insertImageMemoryBarrier(
      vk_commands,
      dest_image,
      0,
      VK_ACCESS_TRANSFER_WRITE_BIT,
      VK_IMAGE_LAYOUT_UNDEFINED,
      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
      VK_PIPELINE_STAGE_TRANSFER_BIT,
      VK_PIPELINE_STAGE_TRANSFER_BIT,
      VkImageSubresourceRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1});

  // Copy source image to host mappable destination
  VkImageCopy copy_region{};
  copy_region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  copy_region.srcSubresource.layerCount = 1;
  copy_region.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  copy_region.dstSubresource.layerCount = 1;
  copy_region.extent.width = width;
  copy_region.extent.height = height;
  copy_region.extent.depth = 1;

  vkCmdCopyImage(vk_commands,
                 texture.getImage(),
                 VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                 dest_image,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                 1,
                 &copy_region);

  // Transition destination image to general layout, required for mapping
  insertImageMemoryBarrier(
      vk_commands,
      dest_image,
      VK_ACCESS_TRANSFER_WRITE_BIT,
      VK_ACCESS_MEMORY_READ_BIT,
      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
      VK_IMAGE_LAYOUT_GENERAL,
      VK_PIPELINE_STAGE_TRANSFER_BIT,
      VK_PIPELINE_STAGE_TRANSFER_BIT,
      VkImageSubresourceRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1});

  // Make it so!
  submitCommandSequence(cmd_buffer, 1000);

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

    ScopeGuard unmap_guard = [&] { vkUnmapMemory(vk_device, vk_device_memory); };

    uint32_t data_size = pixelFormatDataSize(pixel_format);
    uint32_t dest_row_size = width * data_size;
    // skip any initial offset
    src_data += sub_resource_layout.offset;

    // loop over each row copying the data
    auto src_row_pitch = sub_resource_layout.rowPitch;
    std::byte* dest_data;
    int32_t dest_row_pitch;
    if (invert_y) {
      dest_data = pixels + (dest_row_size * (height - 1));
      dest_row_pitch = -dest_row_size;
    } else {
      dest_data = pixels;
      dest_row_pitch = dest_row_size;
    }

    for (uint32_t y = 0; y < height;
         y++, dest_data += dest_row_pitch, src_data += src_row_pitch) {
      std::memcpy(dest_data, src_data, dest_row_size);
    }
    // ScopeGuard will Unmap the memory, which serves as a memory barrier
  }
  // ScopeGuard will free memory and destroy the image
}

Buffer* StagingContext::acquireStagingBuffer(uint64_t size) {
  // TODO(scb): Persistent staging buffers
  // For now we just create and destroy the staging buffer and device memory
  // but this is slow
  CHECK(staging_buffer_ == nullptr);
  auto& resource_mgr = device_context_.getResourceManager();
  // we require a host visible coherent buffer for staging purposes
  staging_buffer_ = resource_mgr.createBaseBuffer("Source staging buffer",
                                                  BufferType::kTransferSource,
                                                  size,
                                                  BufferAccessType::kHostVisible,
                                                  BufferAccessFreq::kDynamic);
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
    auto* vk_dest_texture = static_cast<VulkanTexture2d*>(dest_texture);

    // Ensure image and buffer sizes match
    auto src_size = staging_buffer_->getNumBytes();
    size_t dest_size = dest_texture->getWidth() * dest_texture->getHeight() *
                       pixelFormatDataSize(dest_texture->getPixelFormat());
    // Ensure target buffer is large enough
    RUNTIME_EX_ASSERT(dest_size >= src_size,
                      "Unable to copy staging buffer of " + std::to_string(src_size) +
                          " bytes to device buffer, target buffer is only " +
                          std::to_string(dest_size) + " bytes");

    VkImage dest_vk_image = vk_dest_texture->getImage();
    auto* cmd_buffer = beginCommandRecording();

    VkImageSubresourceRange subresource_range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};

    // transition to TRANSFER_DST_OPTIMAL
    insertImageMemoryBarrier(cmd_buffer->getHandle(),
                             dest_vk_image,
                             0,
                             VK_ACCESS_TRANSFER_WRITE_BIT,
                             VK_IMAGE_LAYOUT_UNDEFINED,
                             VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                             VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT,
                             subresource_range);

    VkBufferImageCopy copy_region = {};

    copy_region.bufferOffset = 0;
    copy_region.bufferRowLength = 0;
    copy_region.bufferImageHeight = 0;

    copy_region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy_region.imageSubresource.mipLevel = 0;
    copy_region.imageSubresource.baseArrayLayer = 0;
    copy_region.imageSubresource.layerCount = 1;

    copy_region.imageOffset = {0, 0, 0};
    copy_region.imageExtent = {dest_texture->getWidth(), dest_texture->getHeight(), 1};

    auto src_vk_buffer = reinterpret_cast<VkBuffer>(staging_buffer_->getResourceHandle());
    vkCmdCopyBufferToImage(cmd_buffer->getHandle(),
                           src_vk_buffer,
                           dest_vk_image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           1,
                           &copy_region);

    // Transition to SHADER_READ_ONLY layout as our only use for uploading images is
    // to use them in shaders
    insertImageMemoryBarrier(cmd_buffer->getHandle(),
                             dest_vk_image,
                             VK_ACCESS_TRANSFER_WRITE_BIT,
                             VK_ACCESS_SHADER_READ_BIT,
                             VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                             VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                             subresource_range);

    submitCommandSequence(cmd_buffer, 1000);
  }
}

VulkanCommandBuffer* StagingContext::beginCommandRecording() {
  auto* cmd_buffer = command_pool_->acquireCommandBuffer();
  cmd_buffer->beginRecording();
  return cmd_buffer;
}

void StagingContext::submitCommandSequence(VulkanCommandBuffer* cmd_buffer,
                                           uint64_t timeout_in_ms) {
  cmd_buffer->endRecordingAndSubmit(device_context_.getGraphicsQueue());
  if (!cmd_buffer->waitForCompletion(timeout_in_ms)) {
    // TODO(scb): is this sufficient? Need a test that hangs (loop in shader?)
    command_pool_->releaseCommandBuffer(cmd_buffer);
    THROW_RUNTIME_EX("Staging context command buffer timeout");
  }
}

void StagingContext::copyBuffer(VkBuffer src_buffer,
                                VkBuffer dest_buffer,
                                VkDeviceSize size) {
  auto* cmd_buffer = beginCommandRecording();

  VkBufferCopy copy_region = {};
  copy_region.srcOffset = 0;  // optional
  copy_region.dstOffset = 0;  // optional
  copy_region.size = size;
  vkCmdCopyBuffer(cmd_buffer->getHandle(), src_buffer, dest_buffer, 1, &copy_region);
  // TODO(scb): memory barrier or semaphore instead of Fence?
  // TODO(scb): configurable timeout?
  submitCommandSequence(cmd_buffer, 1000);
}

}  // namespace gfx
