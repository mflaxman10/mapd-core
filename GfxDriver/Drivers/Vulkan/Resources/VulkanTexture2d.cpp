#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2d.h"

#include "GfxDriver/Drivers/Vulkan/Commands/StagingContext.h"
#include "GfxDriver/Drivers/Vulkan/Resources/Utils.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanBaseBuffer.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanHostVisibleBufferWrapper.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanMemoryMgr.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
#include "Shared/scope.h"

namespace gfx {

VulkanTexture2d::VulkanTexture2d(const DeviceContext& device_ctx,
                                 uint32_t width,
                                 uint32_t height,
                                 PixelFormat pixel_format,
                                 uint32_t num_samples,
                                 ImageUsageBits usage_bits,
                                 TextureSamplerState sampler_state,
                                 const void* pixel_data)
    : Texture2d(device_ctx,
                width,
                height,
                pixel_format,
                num_samples,
                std::move(sampler_state))
    , vk_image_{VK_NULL_HANDLE}
    , vk_image_view_{VK_NULL_HANDLE}
    , vk_sampler_{VK_NULL_HANDLE}
    , vk_usage_bits_{image_usage_bits_to_vk_image_usage_bits(usage_bits)}
    , vk_device_memory_{VK_NULL_HANDLE}
    , vk_memory_requirements_{{}} {
  RUNTIME_EX_ASSERT(width > 0 && height > 0,
                    "Invalid dimensions for the texture. Dimensions must be > 0");
  initResource(pixel_data);
}

VulkanTexture2d::~VulkanTexture2d() {
  cleanupResource();
}

void VulkanTexture2d::initResource(const void* pixel_data) {
  RUNTIME_EX_ASSERT(num_samples_ > 0,
                    "Invalid number of samples " + std::to_string(num_samples_));
  VulkanDeviceContext& vk_device =
      *static_cast<VulkanDeviceContext*>(const_cast<DeviceContext*>(&getDeviceContext()));

  //
  // create image
  //

  // create info
  VkImageCreateInfo image_info = {};
  image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  image_info.imageType = VK_IMAGE_TYPE_2D;
  image_info.extent.width = width_;
  image_info.extent.height = height_;
  image_info.extent.depth = 1;
  image_info.arrayLayers = 1;
  image_info.format = pixel_format_to_vk_format(pixel_format_);
  image_info.samples = num_samples_to_vk_sample_flag_bits(num_samples_);
  image_info.flags = 0;

  // more create info (TBD)
  image_info.mipLevels = 1;
  image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
  image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  image_info.usage = vk_usage_bits_;
  image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

  // create
  VkResult result =
      vkCreateImage(vk_device.getHandle(), &image_info, nullptr, &vk_image_);
  CHECK_VKRESULT(result, "creating image");

  // memory requirements
  vk_memory_requirements_ = {};
  vkGetImageMemoryRequirements(
      vk_device.getHandle(), vk_image_, &vk_memory_requirements_);

  // allocate memory
  result = vk_device.getMemoryManager().alloc(vk_memory_requirements_,
                                              VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                              true,  // enable export
                                              &vk_device_memory_);
  CHECK_VKRESULT(result, "allocating image memory");

  // bind memory to image
  vkBindImageMemory(vk_device.getHandle(), vk_image_, vk_device_memory_, 0);

  //
  // create image view
  //

  VkImageViewCreateInfo view_info = {};
  view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  view_info.image = vk_image_;
  view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
  view_info.format = pixel_format_to_vk_format(pixel_format_);
  view_info.subresourceRange.aspectMask =
      pixel_format_to_vk_image_aspect_flags(pixel_format_);
  view_info.subresourceRange.baseMipLevel = 0;
  view_info.subresourceRange.levelCount = 1;  // @TODO mip support
  view_info.subresourceRange.baseArrayLayer = 0;
  view_info.subresourceRange.layerCount = 1;

  result = vkCreateImageView(vk_device.getHandle(), &view_info, nullptr, &vk_image_view_);
  CHECK_VKRESULT(result, "creating image view");

  //
  // create sampler?
  //

  // always create a sampler for now regardless of TextureSamplerState values
  // we can choose not to use the sampler at descriptor-set-write time if this
  // texture is used as a storage image
  // @TODO(se) simplify TextureSamplerState and allow for explicit "no sampler"
  bool needs_sampler = true;

  if (needs_sampler) {
    VkSamplerCreateInfo sampler_info = {};
    sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler_info.magFilter =
        sampler_filter_mode_to_vk_filter(getSamplerState().magFilterMode);
    sampler_info.minFilter =
        sampler_filter_mode_to_vk_filter(getSamplerState().magFilterMode);

    sampler_info.addressModeU =
        sampler_wrap_mode_to_vk_sampler_address_mode(getSamplerState().wrapModeS);
    sampler_info.addressModeV =
        sampler_wrap_mode_to_vk_sampler_address_mode(getSamplerState().wrapModeT);
    sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;

    sampler_info.anisotropyEnable = VK_FALSE;  // @TODO enable aniso?
    sampler_info.maxAnisotropy = 0.0f;

    sampler_info.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;

    // enable to allow specifying coordinates in [0,textureSize] form
    sampler_info.unnormalizedCoordinates = VK_FALSE;

    // allow compare with fixed value during filtering
    // generally useful for shadow PCF
    sampler_info.compareEnable = VK_FALSE;
    sampler_info.compareOp = VK_COMPARE_OP_ALWAYS;

    // mip-mapping
    sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;  // @TODO support mipmapping
    sampler_info.mipLodBias = 0;
    sampler_info.minLod = 0.0f;
    sampler_info.maxLod = 1.0f;

    result = vkCreateSampler(vk_device.getHandle(), &sampler_info, nullptr, &vk_sampler_);
    CHECK_VKRESULT(result, "creating sampler");
  }

  if (pixel_data) {
    uint64_t num_bytes = width_ * height_ * pixelFormatDataSize(pixel_format_);
    auto& staging = vk_device.getStagingContext();
    auto* staging_buffer =
        static_cast<VulkanBaseBuffer*>(staging.acquireStagingBuffer(num_bytes));
    CHECK(staging_buffer);
    void* buffer_data = nullptr;
    VulkanHostVisibleBufferWrapper::mapImpl(*staging_buffer, &buffer_data);

    CHECK(buffer_data);

    ScopeGuard release_staging = [&] {
      vk_device.getStagingContext().releaseStagingBuffer(this);
    };

    // copy data
    void* buffer_sub_data = (void*)((unsigned char*)buffer_data);
    memcpy(buffer_sub_data, pixel_data, num_bytes);
  }

  setUsable();
}

void VulkanTexture2d::cleanupResourceBase() {
  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());

  if (vk_sampler_ != VK_NULL_HANDLE) {
    vkDestroySampler(vk_device.getHandle(), vk_sampler_, nullptr);
    vk_sampler_ = VK_NULL_HANDLE;
  }

  if (vk_image_view_ != VK_NULL_HANDLE) {
    vkDestroyImageView(vk_device.getHandle(), vk_image_view_, nullptr);
    vk_image_view_ = VK_NULL_HANDLE;
  }

  if (vk_image_ != VK_NULL_HANDLE) {
    vkDestroyImage(vk_device.getHandle(), vk_image_, nullptr);
    vk_image_ = VK_NULL_HANDLE;
  }

  if (vk_device_memory_ != VK_NULL_HANDLE) {
    vk_device.getMemoryManager().free(vk_device_memory_);
    vk_device_memory_ = VK_NULL_HANDLE;
  }

  vk_memory_requirements_ = {};

  makeEmpty();
}

void VulkanTexture2d::makeEmpty() {
  width_ = 0;
  height_ = 0;
}

void VulkanTexture2d::clear(const PixelFormat pixel_format, const void* pixel_data) {
  CHECK(pixel_format_ == pixel_format);
  // clear
}

void VulkanTexture2d::clearRegion(const uint32_t start_x,
                                  const uint32_t start_y,
                                  const uint32_t width,
                                  const uint32_t height,
                                  const PixelFormat pixel_format,
                                  const void* pixel_data) {
  CHECK(pixel_format_ == pixel_format);
  RUNTIME_EX_ASSERT(
      start_x + width <= width_ && start_y + height <= height_,
      "The clear area: [" + std::to_string(start_x) + "," + std::to_string(start_y) +
          "] x [" + std::to_string(start_x + width) + "," +
          std::to_string(start_y + height) +
          "] extends beyond the bounds of the GLTexture2D: " + std::to_string(width_) +
          "x" + std::to_string(height_) + ".");
  // clear region
}

void VulkanTexture2d::resize(uint32_t width, uint32_t height) {
  if (width != width_ || height != height_) {
    RUNTIME_EX_ASSERT(width > 0 && height > 0,
                      "Invalid dimensions " + std::to_string(width) + "x" +
                          std::to_string(height) +
                          " for the texture. Dimensions must be > 0");

    Resource::validateUsability(__FILE__, __LINE__);

    cleanupResourceBase();

    width_ = width;
    height_ = height;

    initResource(nullptr);
  }
}

void VulkanTexture2d::setPixels(const uint32_t width,
                                const uint32_t height,
                                const PixelFormat pixel_format,
                                const void* pixel_data,
                                const uint32_t start_x,
                                const uint32_t start_y) {
  CHECK(pixel_format_ == pixel_format_);

  RUNTIME_EX_ASSERT(num_samples_ == 1,
                    "Cannot copy pixels from to a multi-sampled 2d texture");

  auto my_width = getWidth();
  auto my_height = getHeight();
  RUNTIME_EX_ASSERT(
      start_x < my_width && start_x + width <= my_width && start_y < my_height &&
          start_y + height <= my_height,
      "The area of pixels to set: " + std::to_string(width) + "x" +
          std::to_string(height) + " starting at [" + std::to_string(start_x) + ", " +
          std::to_string(start_y) +
          "] extends beyond the bounds of the textures in the VulkanTexture2d: " +
          std::to_string(my_width) + "x" + std::to_string(my_height) + ".");

  // do
}

void VulkanTexture2d::getPixels(const PixelFormat pixel_format,
                                void* pixel_data,
                                const uint64_t buffer_size) {
  // TODO(croot): check that the pixel format/type of the pbo is compatible with
  // the internal format of the VulkanTexture2dArray
  CHECK(pixel_format == pixel_format_);

  // check buffer size
  auto expected_buffer_size =
      getWidth() * getHeight() * pixelFormatDataSize(pixel_format);
  CHECK(buffer_size == expected_buffer_size);

  // TODO(croot): Should we take into account GL_PACK_ALIGNMENT parameters?
  RUNTIME_EX_ASSERT(num_samples_ == 1,
                    "Cannot get pixels from a multi-sampled 2d texture");

  // do
}

void VulkanTexture2d::getPixels(const uint32_t width,
                                const uint32_t height,
                                const PixelFormat pixel_format,
                                void* pixel_data,
                                const uint64_t buffer_size,
                                const uint32_t start_x,
                                const uint32_t start_y) {
  // TODO(croot): check that the pixel format/type of the pbo is compatible with
  // the internal format of the VulkanTexture2dArray
  CHECK(pixel_format == pixel_format_);

  // check buffer size
  auto expected_buffer_size = width * height * pixelFormatDataSize(pixel_format);
  CHECK(buffer_size == expected_buffer_size);

  // TODO(croot): Should we take into account GL_PACK_ALIGNMENT parameters?
  RUNTIME_EX_ASSERT(num_samples_ == 1,
                    "Cannot get pixels from a multi-sampled 2d texture");

  // do
}

}  // namespace gfx
