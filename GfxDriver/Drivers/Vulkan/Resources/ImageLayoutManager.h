#pragma once

#include <unordered_map>
#include <vector>

#include <vulkan/vulkan.h>
#include <boost/noncopyable.hpp>

#include "GfxDriver/Drivers/Vulkan/Commands/VulkanCommandBuffers.h"
#include "GfxDriver/Resources/Enums.h"

namespace gfx {
class ImageLayoutManager : boost::noncopyable {
 public:
  ImageLayoutManager() = default;
  ~ImageLayoutManager();

  void addOrSetLayout(const VkImage image, const ImageLayout layout);
  const ImageLayout getCurrentLayout(const VkImage image) const;

  void transitionToLayout(const VkImage image,
                          const ImageLayout layout,
                          VulkanCommandBuffer& cmd_buffer,
                          const VkPipelineStageFlags in_stage_mask,
                          const VkPipelineStageFlags out_stage_mask,
                          const VkImageSubresourceRange& subresource_range);

  void transitionToLayout(const std::vector<VkImage>& images,
                          const ImageLayout layout,
                          VulkanCommandBuffer& cmd_buffer,
                          const VkPipelineStageFlags in_stage_mask,
                          const VkPipelineStageFlags out_stage_mask,
                          const VkImageSubresourceRange& subresource_range);

  void remove(const VkImage image);

 private:
  std::unordered_map<VkImage, ImageLayout> layout_map_;
};

}  // namespace gfx
