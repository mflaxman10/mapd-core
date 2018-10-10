#ifndef GFXDRIVER_VULKAN_BASE_VULKAN_WSI_H_
#define GFXDRIVER_VULKAN_BASE_VULKAN_WSI_H_

#include <vulkan/vulkan.h>

#include "Types.h"

#include <memory>
#include <vector>

namespace GfxDriver {
namespace Vulkan {

/**
 * Wrapper for Vulkan Window System Interface implementations. These sit alongside
 * the VkInstance owned by the Platform and are responsible for creating the platform
 * dependent VkSurface for rendering to the display.
 * */

class BaseVulkanWSI {
 public:
  virtual ~BaseVulkanWSI() = default;

  virtual NameVector getRequiredExtensions() = 0;
  virtual VkResult createSurface(VkInstance instance) = 0;
  virtual void destroySurface() = 0;

  virtual const VkSurfaceKHR getSurfaceHandle() const = 0;
};

}  // namespace Vulkan
}  // namespace GfxDriver

#endif  // GFXDRIVER_VULKAN_BASE_VULKAN_WSI_H_
