#include "GfxDriver/Drivers/GL/Resources/GLImageView.h"

#include "GfxDriver/Resources/Texture2d.h"
#include "GfxDriver/Resources/Texture2dArray.h"

namespace gfx {

GLImageView::GLImageView(const Texture2d& image, ImageAspect image_aspect)
    : ImageView(image, image_aspect) {
  initResource(image.getResourceHandle(), image.getPixelFormat());
}

GLImageView::GLImageView(const Texture2dArray& image_array, ImageAspect image_aspect)
    : ImageView(image_array, image_aspect) {
  initResource(image_array.getResourceHandle(), image_array.getPixelFormat());
}

GLImageView::~GLImageView() {
  cleanupResource();
}

void GLImageView::initResource(ResourceHandle image_resource, PixelFormat pixel_format) {
  CHECK(image_resource);
  image_resource_handle_ = image_resource;
  pixel_format_ = pixel_format;
  setUsable();
}

void GLImageView::cleanupResourceBase() {}

void GLImageView::makeEmpty() {}

}  // namespace gfx
