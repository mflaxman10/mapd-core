#include "GfxDriver/Drivers/GL/Resources/GLTexture2d.h"

#include <glbinding-aux/types_to_string.h>
#include <glbinding/gl/functions.h>

#include "GfxDriver/Drivers/GL/MapDGL.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/Resources/GLPixelBuffer2d.h"
#include "GfxDriver/Drivers/GL/Resources/Utils.h"

using namespace gl;

namespace GfxDriver {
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
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_size));

  RUNTIME_EX_ASSERT(width <= max_size,
                    "Cannot resize texture with width " + std::to_string(width) +
                        ". It exceeds the max width of " + std::to_string(max_size));
  RUNTIME_EX_ASSERT(height <= max_size,
                    "Cannot resize texture with height " + std::to_string(height) +
                        ". It exceeds the max height of " + std::to_string(max_size));

  int max_samples = -1;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_MAX_SAMPLES, &max_samples));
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
  MAPD_CHECK_GL_ERROR(glGetIntegerv(binding_target, &curr_tex));

  MAPD_CHECK_GL_ERROR(glBindTexture(target, tex));

  if (num_samples == 1) {
    applyTextureSamplerState(sampler_state, target);
  }

  const auto& gl_pixel_format = pixelFormatToGLEnum(pixel_format);
  if (num_samples > 1) {
    MAPD_CHECK_GL_ERROR(glTexImage2DMultisample(
        target, num_samples, gl_pixel_format.internal_format, width, height, GL_TRUE));
  } else {
    MAPD_CHECK_GL_ERROR(glTexImage2D(target,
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
    MAPD_CHECK_GL_ERROR(glBindTexture(target, curr_tex));
  }
}

GLTexture2d::GLTexture2d(const DeviceContext& device_ctx,
                         uint32_t width,
                         uint32_t height,
                         PixelFormat pixel_format,
                         uint32_t num_samples,
                         TextureSamplerState sampler_state,
                         const void* pixel_data)
    : Texture2d(device_ctx,
                width,
                height,
                pixel_format,
                num_samples,
                std::move(sampler_state))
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

  MAPD_CHECK_GL_ERROR(glGenTextures(1, &texture_id_));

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

void GLTexture2d::cleanupResourceBase() {
  if (texture_id_) {
    MAPD_CHECK_GL_ERROR(glDeleteTextures(1, &texture_id_));
    texture_id_ = 0;
  }

  makeEmpty();
}

void GLTexture2d::makeEmpty() {
  width_ = 0;
  height_ = 0;
  texture_id_ = 0;
}

void GLTexture2d::clear(const PixelFormat pixel_format, const void* pixel_data) {
  CHECK(pixel_format_ == pixel_format);
  const auto& gl_pixel_format = pixelFormatToGLEnum(pixel_format_);
  MAPD_CHECK_GL_ERROR(glClearTexImage(texture_id_,
                                      0,
                                      gl_pixel_format.pixel_format,
                                      gl_pixel_format.pixel_type,
                                      pixel_data));
}

void GLTexture2d::clearRegion(const uint32_t start_x,
                              const uint32_t start_y,
                              const uint32_t width,
                              const uint32_t height,
                              const PixelFormat pixel_format,
                              const void* pixel_data) {
  CHECK(pixel_format_ == pixel_format);
  RUNTIME_EX_ASSERT(
      start_x + width <= width_ && start_y + height <= height_,
      "The clear area: [" + std::to_string(start_x) + "," + std::to_string(start_y) +
          "] x [" + std::to_string(start_x + width) + "," +
          std::to_string(start_y + height) +
          "] extends beyond the bounds of the GLTexture2D: " + std::to_string(width_) +
          "x" + std::to_string(height_) + ".");

  const auto& gl_pixel_format = pixelFormatToGLEnum(pixel_format_);
  MAPD_CHECK_GL_ERROR(glClearTexSubImage(texture_id_,
                                         0,
                                         start_x,
                                         start_y,
                                         0,
                                         width,
                                         height,
                                         1,
                                         gl_pixel_format.pixel_format,
                                         gl_pixel_format.pixel_type,
                                         pixel_data));
}

void GLTexture2d::resize(uint32_t width, uint32_t height) {
  if (width != width_ || height != height_) {
    RUNTIME_EX_ASSERT(width > 0 && height > 0,
                      "Invalid dimensions " + std::to_string(width) + "x" +
                          std::to_string(height) +
                          " for the texture. Dimensions must be > 0");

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
                            const PixelFormat pixel_format,
                            const void* pixel_data,
                            const uint32_t start_x,
                            const uint32_t start_y) {
  CHECK(pixel_format_ == pixel_format_);

  RUNTIME_EX_ASSERT(num_samples_ == 1,
                    "Cannot copy pixels from to a multi-sampled 2d texture");

  auto my_width = getWidth();
  auto my_height = getHeight();
  RUNTIME_EX_ASSERT(
      start_x < my_width && start_x + width <= my_width && start_y < my_height &&
          start_y + height <= my_height,
      "The area of pixels to set: " + std::to_string(width) + "x" +
          std::to_string(height) + " starting at [" + std::to_string(start_x) + ", " +
          std::to_string(start_y) +
          "] extends beyond the bounds of the textures in the GLTexture2d: " +
          std::to_string(my_width) + "x" + std::to_string(my_height) + ".");

  // TODO(croot): do something to verify that the pixel format uploaded matches that of
  // the internal texture?

  // TODO(croot): support mipmaps
  // TODO(croot): support byte offset into pbo data?

  CHECK(target_ == GL_TEXTURE_2D);

  GLint curr_tex;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_TEXTURE_BINDING_2D, &curr_tex));
  MAPD_CHECK_GL_ERROR(glBindTexture(target_, texture_id_));

  const auto& gl_pixel_format = pixelFormatToGLEnum(pixel_format_);
  MAPD_CHECK_GL_ERROR(glTexSubImage2D(target_,
                                      0,
                                      start_x,
                                      start_y,
                                      width,
                                      height,
                                      gl_pixel_format.pixel_format,
                                      gl_pixel_format.pixel_type,
                                      pixel_data));

  if (curr_tex != static_cast<GLint>(texture_id_)) {
    // now reset the context bound state back
    MAPD_CHECK_GL_ERROR(glBindTexture(target_, curr_tex));
  }
}

void GLTexture2d::getPixels(const PixelFormat pixel_format,
                            void* pixel_data,
                            const uint64_t buffer_size) {
  // TODO(croot): check that the pixel format/type of the pbo is compatible with
  // the internal format of the GLTexture2dArray
  CHECK(pixel_format == pixel_format_);

  // check buffer size
  auto expected_buffer_size =
      getWidth() * getHeight() * pixelFormatDataSize(pixel_format);
  CHECK(buffer_size == expected_buffer_size);

  // TODO(croot): Should we take into account GL_PACK_ALIGNMENT parameters?
  RUNTIME_EX_ASSERT(num_samples_ == 1,
                    "Cannot get pixels from a multi-sampled 2d texture");

  CHECK(target_ == GL_TEXTURE_2D);

  GLint curr_tex;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_TEXTURE_BINDING_2D, &curr_tex));
  MAPD_CHECK_GL_ERROR(glBindTexture(target_, texture_id_));

  const auto& gl_pixel_format = pixelFormatToGLEnum(pixel_format_);
  MAPD_CHECK_GL_ERROR(glGetTexImage(
      target_, 0, gl_pixel_format.pixel_format, gl_pixel_format.pixel_type, pixel_data));

  if (curr_tex != static_cast<GLint>(texture_id_)) {
    // now reset the context bound state back
    MAPD_CHECK_GL_ERROR(glBindTexture(target_, curr_tex));
  }
}

void GLTexture2d::getPixels(const uint32_t width,
                            const uint32_t height,
                            const PixelFormat pixel_format,
                            void* pixel_data,
                            const uint64_t buffer_size,
                            const uint32_t start_x,
                            const uint32_t start_y) {
  // TODO(croot): check that the pixel format/type of the pbo is compatible with
  // the internal format of the GLTexture2dArray
  CHECK(pixel_format == pixel_format_);

  // check buffer size
  auto expected_buffer_size = width * height * pixelFormatDataSize(pixel_format);
  CHECK(buffer_size == expected_buffer_size);

  // TODO(croot): Should we take into account GL_PACK_ALIGNMENT parameters?
  RUNTIME_EX_ASSERT(num_samples_ == 1,
                    "Cannot get pixels from a multi-sampled 2d texture");

  CHECK(target_ == GL_TEXTURE_2D);

  // we use the bindless glGetTextureSubImage, so no need to change the binding

  const auto& gl_pixel_format = pixelFormatToGLEnum(pixel_format_);
  MAPD_CHECK_GL_ERROR(glGetTextureSubImage(texture_id_,
                                           0,
                                           start_x,
                                           start_y,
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
}  // namespace GfxDriver
