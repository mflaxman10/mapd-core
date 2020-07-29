#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2dArray.h"

#include "GfxDriver/Drivers/Vulkan/Resources/Utils.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanMemoryMgr.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
#include "GfxDriver/Resources/Texture2d.h"

namespace gfx {

VulkanTexture2dArray::VulkanTexture2dArray(const DeviceContext& device_ctx,
                                           uint32_t width,
                                           uint32_t height,
                                           uint32_t depth,
                                           PixelFormat pixel_format,
                                           uint32_t num_samples,
                                           ImageUsageBits usage_bits,
                                           TextureSamplerState sampler_state)
    : Texture2dArray(device_ctx,
                     width,
                     height,
                     depth,
                     pixel_format,
                     num_samples,
                     std::move(sampler_state))
    , vk_image_(VK_NULL_HANDLE)
    , vk_image_view_{VK_NULL_HANDLE}
    , vk_sampler_{VK_NULL_HANDLE}
    , vk_usage_bits_{image_usage_bits_to_vk_image_usage_bits(usage_bits)}
    , vk_device_memory_(VK_NULL_HANDLE)
    , vk_memory_requirements_({}) {
  RUNTIME_EX_ASSERT(width > 0 && height > 0 && depth > 0,
                    "Invalid dimensions for the texture array. Dimensions must be > 0");
  initResource();
}

VulkanTexture2dArray::~VulkanTexture2dArray() {
  cleanupResource();
}

void VulkanTexture2dArray::initResource() {
  RUNTIME_EX_ASSERT(num_samples_ > 0,
                    "Invalid number of samples " + std::to_string(num_samples_));

  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());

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
  image_info.arrayLayers = depth_;
  image_info.format = pixel_format_to_vk_format(pixel_format_);
  image_info.samples = (VkSampleCountFlagBits)(1 << num_samples_);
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
  view_info.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
  view_info.format = pixel_format_to_vk_format(pixel_format_);
  view_info.subresourceRange.aspectMask =
      pixel_format_to_vk_image_aspect_flags(pixel_format_);
  view_info.subresourceRange.baseMipLevel = 0;
  view_info.subresourceRange.levelCount = 1;  // @TODO mip support
  view_info.subresourceRange.baseArrayLayer = 0;
  view_info.subresourceRange.layerCount = depth_;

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

  setUsable();
}

void VulkanTexture2dArray::cleanupResourceBase() {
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

void VulkanTexture2dArray::validateTexture(Texture2d* texture) {
  // TODO(croot): verify that the texture is either created from the same
  // renderer or a sharable renderer
  RUNTIME_EX_ASSERT(
      texture->getWidth() == width_ && texture->getHeight() == height_ &&
          texture->getPixelFormat() == pixel_format_ &&
          texture->getSamplerState() == sampler_state_ &&
          texture->getNumSamples() == num_samples_,
      "Cannot add texture to VulkanTexture2dArray. It does not meet the validation "
      "requirements. It must have the same width, height, internal format, number of "
      "samples, sampling properties, and be from the same renderer.");
}

void VulkanTexture2dArray::makeEmpty() {
  width_ = 0;
  height_ = 0;
  depth_ = 0;
}

void VulkanTexture2dArray::rebuild(uint32_t width, uint32_t height, uint32_t depth) {
  if (width != width_ || height != height_ || depth != depth_) {
    validateUsability(__FILE__, __LINE__);

    cleanupResourceBase();
    width_ = width;
    height_ = height;
    depth_ = depth;
    initResource();
  }
}

void VulkanTexture2dArray::resize(uint32_t depth) {
  rebuild(width_, height_, depth);
}

void VulkanTexture2dArray::resize(uint32_t width, uint32_t height) {
  rebuild(width, height, depth_);
}

void VulkanTexture2dArray::resize(uint32_t width, uint32_t height, uint32_t depth) {
  rebuild(width, height, depth);
}

void VulkanTexture2dArray::clear(const PixelFormat pixel_format, const void* pixel_data) {
  // do
}

void VulkanTexture2dArray::clearRegion(const int32_t array_idx,
                                       const uint32_t start_x,
                                       const uint32_t start_y,
                                       const uint32_t width,
                                       const uint32_t height,
                                       const PixelFormat pixel_format,
                                       const void* pixel_data) {
  RUNTIME_EX_ASSERT(start_x + width <= width_ && start_y + height <= height_,
                    "The clear area: [" + std::to_string(start_x) + "," +
                        std::to_string(start_y) + "] x [" +
                        std::to_string(start_x + width) + "," +
                        std::to_string(start_y + height) +
                        "] extends beyond the bounds of the GLTexture2DArray: " +
                        std::to_string(width_) + "x" + std::to_string(height_) + ".");
  // do
}

void VulkanTexture2dArray::setPixels(const uint32_t width,
                                     const uint32_t height,
                                     const uint32_t depth,
                                     const PixelFormat pixel_format,
                                     const void* pixel_data,
                                     const uint32_t x_offset,
                                     const uint32_t y_offset,
                                     const uint32_t z_offset) {
  RUNTIME_EX_ASSERT(num_samples_ == 1,
                    "Cannot copy pixels from to a multi-sampled 2d texture array");

  RUNTIME_EX_ASSERT(x_offset + width <= width_,
                    "Invalid dimensions - the xoffset + width (" +
                        std::to_string(x_offset) + " + " + std::to_string(width) +
                        ") > width of the 2d texture array (" + std::to_string(width_) +
                        ")");

  RUNTIME_EX_ASSERT(y_offset + height <= height_,
                    "Invalid dimensions - the yoffset + height (" +
                        std::to_string(y_offset) + " + " + std::to_string(height) +
                        ") > height of the 2d texture array (" + std::to_string(height_) +
                        ")");

  RUNTIME_EX_ASSERT(z_offset + depth <= depth_,
                    "Invalid dimensions - the zoffset + depth (" +
                        std::to_string(z_offset) + " + " + std::to_string(depth) +
                        ") > depth of the 2d texture array (" + std::to_string(depth_) +
                        ")");
  // do
}

void VulkanTexture2dArray::setPixelsAtIndex(const int32_t index,
                                            const uint32_t width,
                                            const uint32_t height,
                                            const PixelFormat pixel_format,
                                            const void* pixel_data,
                                            const uint32_t start_x,
                                            const uint32_t start_y) {
  RUNTIME_EX_ASSERT(index < static_cast<int32_t>(depth_),
                    "Invalid index " + std::to_string(index) +
                        ". The texture array only has " + std::to_string(depth_) +
                        " textures.");
  RUNTIME_EX_ASSERT(num_samples_ == 1,
                    "Cannot copy pixels from to a multi-sampled 2d texture array");
  // do
}

void VulkanTexture2dArray::getPixels(const PixelFormat pixel_format,
                                     void* pixel_data,
                                     const uint64_t buffer_size) {
  auto expected_buffer_size =
      width_ * height_ * depth_ * pixelFormatDataSize(pixel_format);
  CHECK(buffer_size == expected_buffer_size);

  RUNTIME_EX_ASSERT(num_samples_ == 1,
                    "Cannot get pixels from a multi-sampled 2d texture");
  // do
}

}  // namespace gfx
