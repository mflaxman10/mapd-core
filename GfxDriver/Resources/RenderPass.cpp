#include "GfxDriver/Resources/RenderPass.h"

namespace gfx {

RenderPass::RenderPass(const DeviceContext& device_ctx,
                       std::string_view resource_tracking_string)
    : Resource(device_ctx, resource_tracking_string, ResourceType::kRenderPass) {}

}  // namespace gfx
