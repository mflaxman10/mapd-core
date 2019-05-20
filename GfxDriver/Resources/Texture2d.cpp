#include <GfxDriver/RenderError.h>

#include "Texture2d.h"

namespace GfxDriver {

Texture2d::Texture2d(const DeviceContext& deviceCtx,
                     uint32_t width,
                     uint32_t height,
                     PixelFormat pixelFormat,
                     uint32_t numSamples,
                     TextureSamplerState samplerState)
    : Resource(deviceCtx, ResourceType::kTexture2d)
    , _width(width)
    , _height(height)
    , _pixelFormat(pixelFormat)
    , _numSamples(numSamples)
    , _samplerState(std::move(samplerState)) {
  RUNTIME_EX_ASSERT(width > 0 && height > 0,
                    "Invalid dimensions for texture 2d. Dimensions must be > 0");
}

Texture2d::~Texture2d() {}

uint32_t Texture2d::getWidth() const {
  return _width;
}

uint32_t Texture2d::getHeight() const {
  return _height;
}

PixelFormat Texture2d::getPixelFormat() const {
  return _pixelFormat;
}

uint32_t Texture2d::getNumSamples() const {
  return _numSamples;
}

const TextureSamplerState& Texture2d::getSamplerState() const {
  return _samplerState;
}

}  // namespace GfxDriver
