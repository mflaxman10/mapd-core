#include <GfxDriver/RenderError.h>

#include "Texture2dArray.h"

namespace GfxDriver {

Texture2dArray::Texture2dArray(const DeviceContext& deviceCtx,
                               uint32_t width,
                               uint32_t height,
                               uint32_t depth,
                               PixelFormat pixelFormat,
                               uint32_t numSamples,
                               TextureSamplerState samplerState)
    : Resource(deviceCtx, ResourceType::kTexture2dArray)
    , _width(width)
    , _height(height)
    , _depth(depth)
    , _pixelFormat(pixelFormat)
    , _numSamples(numSamples)
    , _samplerState(std::move(samplerState)) {}

Texture2dArray::~Texture2dArray() {}

uint32_t Texture2dArray::getWidth() const {
  return _width;
}

uint32_t Texture2dArray::getHeight() const {
  return _height;
}

uint32_t Texture2dArray::getDepth() const {
  return _depth;
}

PixelFormat Texture2dArray::getPixelFormat() const {
  return _pixelFormat;
}

uint32_t Texture2dArray::getNumSamples() const {
  return _numSamples;
}

const TextureSamplerState& Texture2dArray::getSamplerState() const {
  return _samplerState;
}

}  // namespace GfxDriver
