#include "GfxDriver/Drivers/Vulkan/Resources/ImageLayoutManager.h"

#include <optional>

#include "GfxDriver/RenderError.h"
#include "Logger/Logger.h"

namespace gfx {

ImageLayoutManager::~ImageLayoutManager() {
  LOG_IF(FATAL, !layout_map_.empty())
      << "ImageLayoutManager has not been properly cleared!";
}

void ImageLayoutManager::addOrSetLayout(const VkImage image, const ImageLayout layout) {
  layout_map_[image] = layout;
}

const ImageLayout ImageLayoutManager::getCurrentLayout(const VkImage image) const {
  auto itr = layout_map_.find(image);
  CHECK(itr != layout_map_.end()) << "Failed to find VkImage in ImageLayout map";
  return itr->second;
}

namespace {
static std::pair<VkAccessFlags, VkImageLayout> access_mask_and_image_layout(
    const ImageLayout texture_image_layout) {
  VkAccessFlags access_mask{0};
  VkImageLayout image_layout{VK_IMAGE_LAYOUT_UNDEFINED};
  switch (texture_image_layout) {
    case ImageLayout::kUndefined:
      access_mask = 0;
      image_layout = VK_IMAGE_LAYOUT_UNDEFINED;
      break;
    case ImageLayout::kAttachment:
      access_mask =
          VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT;
      image_layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
      break;
    case ImageLayout::kShaderReadOnly:
      access_mask = VK_ACCESS_SHADER_READ_BIT;
      image_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
      break;
    case ImageLayout::kTransferSrc:
      access_mask = VK_ACCESS_TRANSFER_READ_BIT;
      image_layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
      break;
    case ImageLayout::kTransferDst:
      access_mask = VK_ACCESS_TRANSFER_WRITE_BIT;
      image_layout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
      break;
    case ImageLayout::kMapRead:
      access_mask = VK_ACCESS_MEMORY_READ_BIT;
      image_layout = VK_IMAGE_LAYOUT_GENERAL;
      break;
    case ImageLayout::kMapWrite:
      access_mask = VK_ACCESS_MEMORY_WRITE_BIT;
      image_layout = VK_IMAGE_LAYOUT_GENERAL;
      break;
  }
  return {access_mask, image_layout};
}
}  // namespace

void ImageLayoutManager::transitionToLayout(
    const VkImage image,
    const ImageLayout new_layout,
    VulkanCommandBuffer& cmd_buffer,
    const VkPipelineStageFlags in_stage_mask,
    const VkPipelineStageFlags out_stage_mask,
    const VkImageSubresourceRange& subresource_range) {
  auto itr = layout_map_.find(image);
  CHECK(itr != layout_map_.end()) << "Failed to find VkImage in ImageLayout map";
  if (itr->second != new_layout) {
    auto [in_access_mask, in_vk_layout] = access_mask_and_image_layout(itr->second);
    auto [out_access_mask, out_vk_layout] = access_mask_and_image_layout(new_layout);

    VkImageMemoryBarrier barrier = {};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.srcAccessMask = in_access_mask;
    barrier.dstAccessMask = out_access_mask;
    barrier.oldLayout = in_vk_layout;
    barrier.newLayout = out_vk_layout;
    barrier.image = image;
    barrier.subresourceRange = subresource_range;

    vkCmdPipelineBarrier(cmd_buffer.getHandle(),
                         in_stage_mask,
                         out_stage_mask,
                         0,
                         0,
                         nullptr,
                         0,
                         nullptr,
                         1,
                         &barrier);

    itr->second = new_layout;
  }
}

void ImageLayoutManager::transitionToLayout(
    const std::vector<VkImage>& images,
    const ImageLayout new_layout,
    VulkanCommandBuffer& cmd_buffer,
    const VkPipelineStageFlags in_stage_mask,
    const VkPipelineStageFlags out_stage_mask,
    const VkImageSubresourceRange& subresource_range) {
  CHECK(!images.empty());

  // Get the current layout and ensure all images are in the same layout
  std::optional<ImageLayout> prev_layout;
  for (auto const& image : images) {
    auto itr = layout_map_.find(image);
    RUNTIME_EX_ASSERT(itr != layout_map_.end(),
                      "Failed to find VkImage in ImageLayout map");
    if (prev_layout) {
      CHECK(prev_layout == itr->second)
          << "ImageLayouts out of sync in batch transitionToLayout operation";
    } else {
      prev_layout = itr->second;
    }
    itr->second = new_layout;
  }

  if (prev_layout != new_layout) {
    auto [in_access_mask, in_vk_layout] = access_mask_and_image_layout(*prev_layout);
    auto [out_access_mask, out_vk_layout] = access_mask_and_image_layout(new_layout);

    std::vector<VkImageMemoryBarrier> barriers;
    for (auto const& image : images) {
      VkImageMemoryBarrier barrier = {};
      barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
      barrier.srcAccessMask = in_access_mask;
      barrier.dstAccessMask = out_access_mask;
      barrier.oldLayout = in_vk_layout;
      barrier.newLayout = out_vk_layout;
      barrier.image = image;
      barrier.subresourceRange = subresource_range;
      barriers.push_back(barrier);
    }

    vkCmdPipelineBarrier(cmd_buffer.getHandle(),
                         in_stage_mask,
                         out_stage_mask,
                         0,
                         0,
                         nullptr,
                         0,
                         nullptr,
                         barriers.size(),
                         barriers.data());
  }
}

void ImageLayoutManager::remove(const VkImage image) {
  layout_map_.erase(image);
}

}  // namespace gfx
