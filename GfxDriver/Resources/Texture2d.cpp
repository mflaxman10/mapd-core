#include "GfxDriver/Resources/Texture2d.h"

#include "GfxDriver/RenderError.h"

namespace gfx {

Texture2d::Texture2d(const DeviceContext& device_ctx,
                     std::string_view resource_tracking_string,
                     uint32_t width,
                     uint32_t height,
                     PixelFormat pixel_format,
                     uint32_t num_samples,
                     TextureSamplerState sampler_state)
    : Resource(device_ctx, resource_tracking_string, ResourceType::kTexture2d)
    , width_(width)
    , height_(height)
    , pixel_format_(pixel_format)
    , num_samples_(num_samples)
    , sampler_state_(std::move(sampler_state)) {
  RUNTIME_EX_ASSERT(width > 0 && height > 0,
                    "Invalid dimensions for texture 2d. Dimensions must be > 0");
}

Texture2d::~Texture2d() {}

uint32_t Texture2d::getWidth() const {
  return width_;
}

uint32_t Texture2d::getHeight() const {
  return height_;
}

PixelFormat Texture2d::getPixelFormat() const {
  return pixel_format_;
}

uint32_t Texture2d::getNumSamples() const {
  return num_samples_;
}

const TextureSamplerState& Texture2d::getSamplerState() const {
  return sampler_state_;
}

}  // namespace gfx
