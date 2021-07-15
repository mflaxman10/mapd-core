#include "GfxDriver/Resources/Texture2dArray.h"

#include "GfxDriver/RenderError.h"

namespace gfx {

Texture2dArray::Texture2dArray(const DeviceContext& device_ctx,
                               std::string_view resource_tracking_string,
                               uint32_t width,
                               uint32_t height,
                               uint32_t depth,
                               PixelFormat pixel_format,
                               uint32_t num_samples,
                               TextureSamplerState sampler_state)
    : Resource(device_ctx, resource_tracking_string, ResourceType::kTexture2dArray)
    , width_(width)
    , height_(height)
    , depth_(depth)
    , pixel_format_(pixel_format)
    , num_samples_(num_samples)
    , sampler_state_(std::move(sampler_state)) {}

Texture2dArray::~Texture2dArray() {}

uint32_t Texture2dArray::getWidth() const {
  return width_;
}

uint32_t Texture2dArray::getHeight() const {
  return height_;
}

uint32_t Texture2dArray::getDepth() const {
  return depth_;
}

PixelFormat Texture2dArray::getPixelFormat() const {
  return pixel_format_;
}

uint32_t Texture2dArray::getNumSamples() const {
  return num_samples_;
}

const TextureSamplerState& Texture2dArray::getSamplerState() const {
  return sampler_state_;
}

}  // namespace gfx
