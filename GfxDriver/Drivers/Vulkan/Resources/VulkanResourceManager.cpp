#include "GfxDriver/Drivers/Vulkan/Resources/VulkanResourceManager.h"

namespace gfx {

VulkanResourceManager::VulkanResourceManager(const DeviceContext& device_ctx,
                                             const ShaderManager& shader_mgr)
    : ResourceManager(device_ctx, shader_mgr) {}

}  // namespace gfx
