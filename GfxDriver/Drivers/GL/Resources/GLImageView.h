#pragma once

#include "GfxDriver/Resources/ImageView.h"

namespace gfx {

class GLImageView : public ImageView {
 public:
  explicit GLImageView(const Texture2d& image, ImageAspect image_aspect);
  explicit GLImageView(const Texture2dArray& image_array, ImageAspect image_aspect);
  ~GLImageView() override;
  GLImageView() = delete;

  ResourceHandle getResourceHandle() const final { return image_resource_handle_; }

 protected:
  ResourceHandle image_resource_handle_;
  PixelFormat pixel_format_;

  void initResource(ResourceHandle image_resource, PixelFormat pixel_format);

  void cleanupResourceBase() final;
  void makeEmpty() final;
};

};  // namespace gfx
