#pragma once

#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/Resource.h"
#include "GfxDriver/Resources/TextureSamplerState.h"
#include "GfxDriver/Types.h"

namespace gfx {

class Texture : public Resource {
 public:
  explicit Texture(const DeviceContext& device_ctx,
                   std::string_view resource_tracking_string,
                   uint32_t width,
                   uint32_t height,
                   uint32_t depth,
                   PixelFormat pixel_format,
                   uint32_t num_samples,
                   bool is_array_texture,
                   TextureSamplerState sampler_state = TextureSamplerState(),
                   const void* pixel_data = nullptr);
  ~Texture() override;
  Texture() = delete;

  uint32_t getWidth() const;
  uint32_t getHeight() const;
  uint32_t getDepth() const;
  PixelFormat getPixelFormat() const;
  uint32_t getNumSamples() const;
  bool isArrayTexture() const;
  const TextureSamplerState& getSamplerState() const;

  virtual void resize(const uint32_t width,
                      const uint32_t height,
                      const uint32_t depth) = 0;

  // clearPixels performs an immediate CommandList flush in Vulkan
  virtual void clearPixels() = 0;

  virtual void setPixels(const uint32_t width,
                         const uint32_t height,
                         const uint32_t depth,
                         const PixelFormat pixel_format,
                         const void* pixel_data) = 0;
  virtual void getPixels(const uint32_t width,
                         const uint32_t height,
                         const uint32_t depth,
                         const PixelFormat pixel_format,
                         void* pixel_data,
                         const uint64_t buffer_size) const = 0;

 protected:
  uint32_t width_;
  uint32_t height_;
  uint32_t depth_;
  PixelFormat pixel_format_;
  uint32_t num_samples_;
  bool is_array_texture_;
  TextureSamplerState sampler_state_;

  virtual void initResource(const void* pixel_data) = 0;
};

};  // namespace gfx
