#pragma once

#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/Resource.h"
#include "GfxDriver/Types.h"

namespace gfx {

class ImageView : public Resource {
 public:
  explicit ImageView(const Texture2d& image, ImageAspect image_aspect);
  explicit ImageView(const Texture2dArray& image_array, ImageAspect image_aspect);
  ~ImageView() override {}
  ImageView() = delete;

 protected:
  ImageAspect image_aspect_;
};

};  // namespace gfx
