#include "GfxDriver/Drivers/GL/Resources/GLTexture2d.h"

#include <glbinding-aux/types_to_string.h>
#include <glbinding/gl/functions.h>

#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/Resources/GLPixelBuffer2d.h"
#include "GfxDriver/Drivers/GL/Resources/Utils.h"

using namespace gl;

namespace gfx {
namespace GL {

static void resizeTexture2d(GLenum target,
                            GLuint tex,
                            GLint width,
                            GLint height,
                            PixelFormat pixel_format,
                            int num_samples,
                            const TextureSamplerState& sampler_state,
                            const void* pixel_data) {
  int max_size = -1;
  CHECK_GL_ERROR(glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_size));

  RUNTIME_EX_ASSERT(width <= max_size,
                    "Cannot resize texture with width " + std::to_string(width) +
                        ". It exceeds the max width of " + std::to_string(max_size));
  RUNTIME_EX_ASSERT(height <= max_size,
                    "Cannot resize texture with height " + std::to_string(height) +
                        ". It exceeds the max height of " + std::to_string(max_size));

  int max_samples = -1;
  CHECK_GL_ERROR(glGetIntegerv(GL_MAX_SAMPLES, &max_samples));
  RUNTIME_EX_ASSERT(num_samples <= max_samples,
                    "Cannot resize texture with " + std::to_string(num_samples) +
                        " samples. The render context only supports " +
                        std::to_string(max_samples) + " samples.");

  GLenum binding_target = GL_TEXTURE_BINDING_2D;

  CHECK(num_samples > 0);

  RUNTIME_EX_ASSERT(
      !pixel_data || num_samples == 1,
      "Initializing a multisampled 2D texture with pixel data is unsupported.");

  if (num_samples > 1) {
    if (target != GL_TEXTURE_2D_MULTISAMPLE) {
      LOG(WARNING) << "resizeTexture2d(): target " << target
                   << " is the wrong type for a 2D texture with multisampling. Changing "
                      "the target to "
                   << GL_TEXTURE_2D_MULTISAMPLE << ".";
      target = GL_TEXTURE_2D_MULTISAMPLE;
    }

    binding_target = GL_TEXTURE_BINDING_2D_MULTISAMPLE;
  } else if (target != GL_TEXTURE_2D) {
    LOG(WARNING) << "resizeTexture2d(): target " << target
                 << " is the wrong type for a 2D texture without multisampling. Changing "
                    "the target to "
                 << GL_TEXTURE_2D << ".";
    target = GL_TEXTURE_2D;
  }

  GLint curr_tex;
  CHECK_GL_ERROR(glGetIntegerv(binding_target, &curr_tex));

  CHECK_GL_ERROR(glBindTexture(target, tex));

  if (num_samples == 1) {
    applyTextureSamplerState(sampler_state, target);
  }

  const auto& gl_pixel_format = pixelFormatToGLEnum(pixel_format);
  if (num_samples > 1) {
    CHECK_GL_ERROR(glTexImage2DMultisample(
        target, num_samples, gl_pixel_format.internal_format, width, height, GL_TRUE));
  } else {
    CHECK_GL_ERROR(glTexImage2D(target,
                                0,
                                gl_pixel_format.internal_format,
                                width,
                                height,
                                0,
                                gl_pixel_format.pixel_format,
                                gl_pixel_format.pixel_type,
                                pixel_data));
  }

  if (curr_tex != static_cast<GLint>(tex)) {
    // now reset the context bound state back
    CHECK_GL_ERROR(glBindTexture(target, curr_tex));
  }
}

GLTexture2d::GLTexture2d(const DeviceContext& device_ctx,
                         std::string_view resource_tracking_string,
                         uint32_t width,
                         uint32_t height,
                         PixelFormat pixel_format,
                         uint32_t num_samples,
                         TextureSamplerState sampler_state,
                         const void* pixel_data)
    : Texture(device_ctx,
              resource_tracking_string,
              width,
              height,
              1,
              pixel_format,
              num_samples,
              false,
              std::move(sampler_state),
              pixel_data)
    , texture_id_(0) {
  RUNTIME_EX_ASSERT(width > 0 && height > 0,
                    "Invalid dimensions for the texture. Dimensions must be > 0");
  initResource(pixel_data);
}

GLTexture2d::~GLTexture2d() {
  cleanupResource();
}

GLenum GLTexture2d::getTarget() const {
  if (num_samples_ > 1) {
    return GL_TEXTURE_2D_MULTISAMPLE;
  }
  return GL_TEXTURE_2D;
}

void GLTexture2d::initResource(const GLvoid* pixel_data) {
  RUNTIME_EX_ASSERT(num_samples_ > 0,
                    "Invalid number of samples " + std::to_string(num_samples_));

  if (num_samples_ > 1) {
    target_ = GL_TEXTURE_2D_MULTISAMPLE;
  } else {
    target_ = GL_TEXTURE_2D;
  }

  CHECK_GL_ERROR(glGenTextures(1, &texture_id_));

  resizeTexture2d(target_,
                  texture_id_,
                  width_,
                  height_,
                  pixel_format_,
                  num_samples_,
                  sampler_state_,
                  pixel_data);

  setUsable();
}

uint64_t GLTexture2d::getGpuAllocationSize() const {
  // This is the minimum. Alignment and other requirements may grow it in the driver
  return width_ * height_ * pixelFormatDataSize(pixel_format_);
}

void GLTexture2d::cleanupResourceBase() {
  if (texture_id_) {
    CHECK_GL_ERROR(glDeleteTextures(1, &texture_id_));
    texture_id_ = 0;
  }

  makeEmpty();
}

void GLTexture2d::makeEmpty() {
  width_ = 0;
  height_ = 0;
  texture_id_ = 0;
}

void GLTexture2d::clearPixels() {
  const auto& gl_pixel_format = pixelFormatToGLEnum(pixel_format_);
  CHECK_GL_ERROR(glClearTexImage(
      texture_id_, 0, gl_pixel_format.pixel_format, gl_pixel_format.pixel_type, nullptr));
}

void GLTexture2d::resize(uint32_t width, uint32_t height, uint32_t depth) {
  if (width != width_ || height != height_) {
    RUNTIME_EX_ASSERT(width > 0 && height > 0,
                      "Invalid dimensions " + std::to_string(width) + "x" +
                          std::to_string(height) +
                          " for the texture. Dimensions must be > 0");

    RUNTIME_EX_ASSERT(depth == 1,
                      "Invalid texture depth in GLTexture2d: " + std::to_string(depth));

    Resource::validateUsability(__FILE__, __LINE__);

    width_ = width;
    height_ = height;

    // TODO(croot): do we need to supply the sample props down on a resize or will
    // the stay intact?
    resizeTexture2d(target_,
                    texture_id_,
                    width_,
                    height_,
                    pixel_format_,
                    num_samples_,
                    sampler_state_,
                    nullptr);
  }
}

void GLTexture2d::setPixels(const uint32_t width,
                            const uint32_t height,
                            const uint32_t depth,
                            const PixelFormat pixel_format,
                            const void* pixel_data) {
  CHECK(pixel_format_ == pixel_format_);

  RUNTIME_EX_ASSERT(num_samples_ == 1,
                    "Cannot copy pixels from to a multi-sampled 2d texture");

  auto my_width = getWidth();
  auto my_height = getHeight();
  RUNTIME_EX_ASSERT(
      width <= my_width && height <= my_height,
      "The area of pixels to set: " + std::to_string(width) + "x" +
          std::to_string(height) +
          " extends beyond the bounds of the textures in the GLTexture2d: " +
          std::to_string(my_width) + "x" + std::to_string(my_height) + ".");

  RUNTIME_EX_ASSERT(depth == 1,
                    "Invalid texture depth in GLTexture2d: " + std::to_string(depth));

  // TODO(croot): do something to verify that the pixel format uploaded matches that
  // of the internal texture?

  // TODO(croot): support mipmaps
  // TODO(croot): support byte offset into pbo data?

  CHECK(target_ == GL_TEXTURE_2D);

  GLint curr_tex;
  CHECK_GL_ERROR(glGetIntegerv(GL_TEXTURE_BINDING_2D, &curr_tex));
  CHECK_GL_ERROR(glBindTexture(target_, texture_id_));

  const auto& gl_pixel_format = pixelFormatToGLEnum(pixel_format_);
  CHECK_GL_ERROR(glTexSubImage2D(target_,
                                 0,
                                 0,
                                 0,
                                 width,
                                 height,
                                 gl_pixel_format.pixel_format,
                                 gl_pixel_format.pixel_type,
                                 pixel_data));

  if (curr_tex != static_cast<GLint>(texture_id_)) {
    // now reset the context bound state back
    CHECK_GL_ERROR(glBindTexture(target_, curr_tex));
  }
}

void GLTexture2d::getPixels(const uint32_t width,
                            const uint32_t height,
                            const uint32_t depth,
                            const PixelFormat pixel_format,
                            void* pixel_data,
                            const uint64_t buffer_size) const {
  // TODO(croot): check that the pixel format/type of the pbo is compatible with
  // the internal format of the GLTexture2dArray
  CHECK(pixel_format == pixel_format_);

  // check dimensions
  CHECK_LE(width, getWidth());
  CHECK_LE(height, getHeight());
  CHECK_EQ(depth, getDepth());

  // check buffer size
  auto expected_buffer_size = width * height * pixelFormatDataSize(pixel_format);
  CHECK_EQ(buffer_size, expected_buffer_size);

  // TODO(croot): Should we take into account GL_PACK_ALIGNMENT parameters?
  RUNTIME_EX_ASSERT(num_samples_ == 1,
                    "Cannot get pixels from a multi-sampled 2d texture");

  CHECK(target_ == GL_TEXTURE_2D);

  const auto& gl_pixel_format = pixelFormatToGLEnum(pixel_format_);
  CHECK_GL_ERROR(glGetTextureSubImage(texture_id_,
                                      0,
                                      0,
                                      0,
                                      0,
                                      width,
                                      height,
                                      1,
                                      gl_pixel_format.pixel_format,
                                      gl_pixel_format.pixel_type,
                                      buffer_size,
                                      pixel_data));
}

}  // namespace GL
}  // namespace gfx
