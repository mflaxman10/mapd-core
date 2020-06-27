#include "GfxDriver/Resources/RenderPass.h"

namespace gfx {

RenderPass::RenderPass(const DeviceContext& device_ctx)
    : Resource(device_ctx, ResourceType::kRenderPass) {}

}  // namespace gfx
