#pragma once

#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/Resource.h"
#include "GfxDriver/Resources/TextureSamplerState.h"
#include "GfxDriver/Types.h"

namespace GfxDriver {

class Texture2dArray : public Resource {
 public:
  explicit Texture2dArray(const DeviceContext& device_ctx,
                          uint32_t width,
                          uint32_t height,
                          uint32_t depth,
                          PixelFormat pixel_format,
                          uint32_t num_samples = 1,
                          TextureSamplerState sampler_state = TextureSamplerState());
  ~Texture2dArray() override;
  Texture2dArray() = delete;

  uint32_t getWidth() const;
  uint32_t getHeight() const;
  uint32_t getDepth() const;
  PixelFormat getPixelFormat() const;
  uint32_t getNumSamples() const;
  const TextureSamplerState& getSamplerState() const;

  virtual void resize(const uint32_t depth) = 0;
  virtual void resize(const uint32_t width, const uint32_t height) = 0;
  virtual void resize(const uint32_t width,
                      const uint32_t height,
                      const uint32_t depth) = 0;
  virtual void clear(const PixelFormat pixel_format,
                     const void* pixel_data = nullptr) = 0;
  virtual void clearRegion(const int32_t index,
                           const uint32_t start_x,
                           const uint32_t start_y,
                           const uint32_t width,
                           const uint32_t height,
                           const PixelFormat pixel_format,
                           const void* pixel_data = nullptr) = 0;
  virtual void setPixels(const uint32_t width,
                         const uint32_t height,
                         const uint32_t depth,
                         const PixelFormat pixel_format,
                         const void* pixel_data,
                         const uint32_t start_x = 0,
                         const uint32_t start_y = 0,
                         const uint32_t start_z = 0) = 0;
  virtual void setPixelsAtIndex(const int32_t index,
                                const uint32_t width,
                                const uint32_t height,
                                const PixelFormat pixel_format,
                                const void* pixel_data,
                                const uint32_t start_x = 0,
                                const uint32_t start_y = 0) = 0;
  virtual void getPixels(const PixelFormat pixel_format,
                         void* pixel_data,
                         const uint64_t buffer_size) = 0;

 protected:
  uint32_t width_;
  uint32_t height_;
  uint32_t depth_;
  PixelFormat pixel_format_;
  uint32_t num_samples_;
  TextureSamplerState sampler_state_;

  virtual void initResource() = 0;
};

};  // namespace GfxDriver
