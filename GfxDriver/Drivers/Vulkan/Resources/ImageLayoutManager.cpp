#include "GfxDriver/Drivers/Vulkan/Resources/ImageLayoutManager.h"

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

void ImageLayoutManager::transitionToLayout(
    const VkImage image,
    const ImageLayout new_layout,
    VulkanCommandBuffer& cmd_buffer,
    const VkPipelineStageFlags in_stage_mask,
    const VkPipelineStageFlags out_stage_mask,
    const VkImageSubresourceRange& subresource_range) {
  auto itr = layout_map_.find(image);
  RUNTIME_EX_ASSERT(itr != layout_map_.end(),
                    "Failed to find VkImage in ImageLayout map");
  if (itr->second != new_layout) {
    cmd_buffer.insertImageLayoutTransition(
        image, itr->second, new_layout, in_stage_mask, out_stage_mask, subresource_range);
    itr->second = new_layout;
  }
}

void ImageLayoutManager::remove(const VkImage image) {
  layout_map_.erase(image);
}

}  // namespace gfx
