#pragma once

#include "GfxDriver/Resources/Resource.h"
#include "GfxDriver/Resources/TextureSamplerState.h"
#include "GfxDriver/Types.h"

namespace gfx {

class ImageSampler : public Resource {
 public:
  explicit ImageSampler(const Texture2d& image);
  explicit ImageSampler(const Texture2dArray& image_array);
  ~ImageSampler() override {}
  ImageSampler() = delete;

 protected:
  TextureSamplerState texture_sampler_state_;
};

};  // namespace gfx
