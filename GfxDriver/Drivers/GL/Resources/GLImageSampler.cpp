#include "GfxDriver/Drivers/GL/Resources/GLImageSampler.h"

#include "GfxDriver/Resources/Texture2d.h"
#include "GfxDriver/Resources/Texture2dArray.h"

namespace gfx {

GLImageSampler::GLImageSampler(const Texture2d& image) : ImageSampler(image) {}

GLImageSampler::GLImageSampler(const Texture2dArray& image_array)
    : ImageSampler(image_array) {}

GLImageSampler::~GLImageSampler() {
  cleanupResource();
}

void GLImageSampler::cleanupResourceBase() {}

void GLImageSampler::makeEmpty() {}

}  // namespace gfx
