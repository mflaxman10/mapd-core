#include "GfxDriver/Drivers/Vulkan/Resources/VulkanImageSampler.h"

#include "GfxDriver/Drivers/Vulkan/Resources/Utils.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
#include "GfxDriver/Resources/Texture2d.h"
#include "GfxDriver/Resources/Texture2dArray.h"

namespace gfx {

namespace {

VkFilter sampler_filter_mode_to_vk_filter(SamplerFilterMode sampler_filter_mode) {
  switch (sampler_filter_mode) {
    case SamplerFilterMode::kLinear:
      return VK_FILTER_LINEAR;
    case SamplerFilterMode::kNearest:
      return VK_FILTER_NEAREST;
  }
  return VK_FILTER_NEAREST;
}

VkSamplerAddressMode sampler_wrap_mode_to_vk_sampler_address_mode(
    SamplerWrapMode sampler_wrap_mode) {
  switch (sampler_wrap_mode) {
    case SamplerWrapMode::kRepeat:
      return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    case SamplerWrapMode::kMirrorRepeat:
      return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    case SamplerWrapMode::kClampEdge:
      return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    case SamplerWrapMode::kClampBorder:
      return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    case SamplerWrapMode::kCOUNT:
      CHECK(false);
  }
  return VK_SAMPLER_ADDRESS_MODE_REPEAT;
}

}  // end namespace

VulkanImageSampler::VulkanImageSampler(const Texture2d& image)
    : ImageSampler(image), vk_sampler_(VK_NULL_HANDLE) {
  initResource();
}

VulkanImageSampler::VulkanImageSampler(const Texture2dArray& image_array)
    : ImageSampler(image_array), vk_sampler_(VK_NULL_HANDLE) {
  initResource();
}

VulkanImageSampler::~VulkanImageSampler() {
  cleanupResource();
}

void VulkanImageSampler::initResource() {
  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());

  VkSamplerCreateInfo sampler_info = {};
  sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
  sampler_info.magFilter =
      sampler_filter_mode_to_vk_filter(texture_sampler_state_.magFilterMode);
  sampler_info.minFilter =
      sampler_filter_mode_to_vk_filter(texture_sampler_state_.magFilterMode);

  sampler_info.addressModeU =
      sampler_wrap_mode_to_vk_sampler_address_mode(texture_sampler_state_.wrapModeS);
  sampler_info.addressModeV =
      sampler_wrap_mode_to_vk_sampler_address_mode(texture_sampler_state_.wrapModeT);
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

  VkResult result =
      vkCreateSampler(vk_device.getHandle(), &sampler_info, nullptr, &vk_sampler_);
  CHECK_VKRESULT(result, "creating sampler");

  setUsable();
}

void VulkanImageSampler::cleanupResourceBase() {
  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());

  if (vk_sampler_ != VK_NULL_HANDLE) {
    vkDestroySampler(vk_device.getHandle(), vk_sampler_, nullptr);
    vk_sampler_ = VK_NULL_HANDLE;
  }
}

void VulkanImageSampler::makeEmpty() {
  // nothing to do?
}

}  // namespace gfx
