#pragma once

#include "GfxDriver/Resources/ImageSampler.h"

namespace gfx {

class GLImageSampler : public ImageSampler {
 public:
  explicit GLImageSampler(const Texture2d& image);
  explicit GLImageSampler(const Texture2dArray& image_array);
  ~GLImageSampler() override;
  GLImageSampler() = delete;

  ResourceHandle getResourceHandle() const final {
    CHECK(false);
    return ResourceHandle{};
  }

 protected:
  void cleanupResourceBase() final;
  void makeEmpty() final;
};

};  // namespace gfx
