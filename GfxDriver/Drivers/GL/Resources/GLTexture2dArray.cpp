#include "GfxDriver/Drivers/GL/Resources/GLTexture2dArray.h"

#include <glbinding-aux/types_to_string.h>
#include <glbinding/gl/functions.h>

#include "GfxDriver/Drivers/GL/MapDGL.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/Resources/GLPixelBuffer2d.h"
#include "GfxDriver/Drivers/GL/Resources/Utils.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

static GLuint createTexture2dArray(GLenum& target,
                                   GLint width,
                                   GLint height,
                                   GLint depth,
                                   PixelFormat pixel_format,
                                   int num_samples) {
  int max_size = -1;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_size));

  RUNTIME_EX_ASSERT(width <= max_size,
                    "Cannot create texture array with width " + std::to_string(width) +
                        ". It exceeds the max width of " + std::to_string(max_size));
  RUNTIME_EX_ASSERT(height <= max_size,
                    "Cannot create texture array with height " + std::to_string(height) +
                        ". It exceeds the max height of " + std::to_string(max_size));
  RUNTIME_EX_ASSERT(depth <= max_size,
                    "Cannot create texture array with depth " + std::to_string(depth) +
                        ". It exceeds the max depth of " + std::to_string(max_size));

  int max_samples = -1;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_MAX_SAMPLES, &max_samples));
  RUNTIME_EX_ASSERT(num_samples <= max_samples,
                    "Cannot create texture array with " + std::to_string(num_samples) +
                        " samples. The render context only supports " +
                        std::to_string(max_samples) + " samples.");

  GLenum binding_target = GL_TEXTURE_BINDING_2D_ARRAY;

  CHECK(num_samples > 0);
  if (num_samples > 1) {
    if (target != GL_TEXTURE_2D_MULTISAMPLE_ARRAY) {
      LOG(WARNING) << "createTexture2dArray(): target " << target
                   << " is the wrong type for a 2D texture array with multisampling. "
                      "Changing the target to "
                   << GL_TEXTURE_2D_MULTISAMPLE_ARRAY << ".";
      target = GL_TEXTURE_2D_MULTISAMPLE_ARRAY;
    }

    binding_target = GL_TEXTURE_BINDING_2D_MULTISAMPLE_ARRAY;
  } else if (target != GL_TEXTURE_2D_ARRAY) {
    LOG(WARNING) << "createTexture2dArray(): target " << target
                 << " is the wrong type for a 2D texture without multisampling. Changing "
                    "the target to "
                 << GL_TEXTURE_2D_ARRAY << ".";
    target = GL_TEXTURE_2D_ARRAY;
  }

  GLuint texture_array_id;
  MAPD_CHECK_GL_ERROR(glGenTextures(1, &texture_array_id));

  GLint curr_tex;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(binding_target, &curr_tex));

  MAPD_CHECK_GL_ERROR(glBindTexture(target, texture_array_id));

  const auto& gl_pixel_format = pixelFormatToGLEnum(pixel_format);

  if (num_samples > 1) {
    MAPD_CHECK_GL_ERROR(glTexStorage3DMultisample(target,
                                                  num_samples,
                                                  gl_pixel_format.internal_format,
                                                  width,
                                                  height,
                                                  depth,
                                                  GL_TRUE));
  } else {
    MAPD_CHECK_GL_ERROR(
        glTexStorage3D(target, 1, gl_pixel_format.internal_format, width, height, depth));
  }

  if (curr_tex != static_cast<GLint>(texture_array_id)) {
    // now reset the context bound state back
    MAPD_CHECK_GL_ERROR(glBindTexture(target, curr_tex));
  }

  return texture_array_id;
}

GLTexture2dArray::GLTexture2dArray(const DeviceContext& device_ctx,
                                   uint32_t width,
                                   uint32_t height,
                                   uint32_t depth,
                                   PixelFormat pixel_format,
                                   uint32_t num_samples,
                                   TextureSamplerState sampler_state)
    : Texture2dArray(device_ctx,
                     width,
                     height,
                     depth,
                     pixel_format,
                     num_samples,
                     std::move(sampler_state))
    , texture_array_id_(0) {
  RUNTIME_EX_ASSERT(width > 0 && height > 0 && depth > 0,
                    "Invalid dimensions for the texture array. Dimensions must be > 0");
  initResource();
}

GLTexture2dArray::~GLTexture2dArray() {
  cleanupResource();
}

GLenum GLTexture2dArray::getTarget() const {
  if (num_samples_ > 1) {
    return GL_TEXTURE_2D_MULTISAMPLE_ARRAY;
  }
  return GL_TEXTURE_2D_ARRAY;
}

void GLTexture2dArray::initResource() {
  RUNTIME_EX_ASSERT(num_samples_ > 0,
                    "Invalid number of samples " + std::to_string(num_samples_));

  if (num_samples_ > 1) {
    target_ = GL_TEXTURE_2D_MULTISAMPLE_ARRAY;
  } else {
    target_ = GL_TEXTURE_2D_ARRAY;
  }

  texture_array_id_ =
      createTexture2dArray(target_, width_, height_, depth_, pixel_format_, num_samples_);

  setUsable();
}

void GLTexture2dArray::cleanupResourceBase() {
  if (texture_array_id_) {
    MAPD_CHECK_GL_ERROR(glDeleteTextures(1, &texture_array_id_));
    texture_array_id_ = 0;
  }

  makeEmpty();
}

void GLTexture2dArray::validateTexture(Texture2d* texture) {
  // TODO(croot): verify that the texture is either created from the same
  // renderer or a sharable renderer
  RUNTIME_EX_ASSERT(
      texture->getWidth() == width_ && texture->getHeight() == height_ &&
          texture->getPixelFormat() == pixel_format_ &&
          texture->getSamplerState() == sampler_state_ &&
          texture->getNumSamples() == num_samples_,
      "Cannot add texture to GLTexture2dArray. It does not meet the validation "
      "requirements. It must have the same width, height, internal format, number of "
      "samples, sampling properties, and be from the same renderer.");
}

void GLTexture2dArray::makeEmpty() {
  width_ = 0;
  height_ = 0;
  depth_ = 0;
  texture_array_id_ = 0;
}

void GLTexture2dArray::rebuild(uint32_t width, uint32_t height, uint32_t depth) {
  if (width != width_ || height != height_ || depth != depth_) {
    validateUsability(__FILE__, __LINE__);

    cleanupResourceBase();
    texture_array_id_ =
        createTexture2dArray(target_, width, height, depth, pixel_format_, num_samples_);
    width_ = width;
    height_ = height;
    depth_ = depth;
  }
}

void GLTexture2dArray::resize(uint32_t depth) {
  rebuild(width_, height_, depth);
}

void GLTexture2dArray::resize(uint32_t width, uint32_t height) {
  rebuild(width, height, depth_);
}

void GLTexture2dArray::resize(uint32_t width, uint32_t height, uint32_t depth) {
  rebuild(width, height, depth);
}

void GLTexture2dArray::clear(const PixelFormat pixel_format, const void* pixel_data) {
  const auto& gl_pixel_format = pixelFormatToGLEnum(pixel_format);
  MAPD_CHECK_GL_ERROR(glClearTexImage(texture_array_id_,
                                      0,
                                      gl_pixel_format.pixel_format,
                                      gl_pixel_format.pixel_type,
                                      pixel_data));
}

void GLTexture2dArray::clearRegion(const int32_t array_idx,
                                   const uint32_t start_x,
                                   const uint32_t start_y,
                                   const uint32_t width,
                                   const uint32_t height,
                                   const PixelFormat pixel_format,
                                   const void* pixel_data) {
  RUNTIME_EX_ASSERT(start_x + width <= width_ && start_y + height <= height_,
                    "The clear area: [" + std::to_string(start_x) + "," +
                        std::to_string(start_y) + "] x [" +
                        std::to_string(start_x + width) + "," +
                        std::to_string(start_y + height) +
                        "] extends beyond the bounds of the GLTexture2DArray: " +
                        std::to_string(width_) + "x" + std::to_string(height_) + ".");
  const auto& gl_pixel_format = pixelFormatToGLEnum(pixel_format);
  if (array_idx == -1) {
    glClearTexSubImage(texture_array_id_,
                       0,
                       start_x,
                       start_y,
                       0,
                       width,
                       height,
                       depth_,
                       gl_pixel_format.pixel_format,
                       gl_pixel_format.pixel_type,
                       pixel_data);
  } else {
    glClearTexSubImage(texture_array_id_,
                       0,
                       start_x,
                       start_y,
                       array_idx,
                       width,
                       height,
                       1,
                       gl_pixel_format.pixel_format,
                       gl_pixel_format.pixel_type,
                       pixel_data);
  }
}

void GLTexture2dArray::setPixels(const uint32_t width,
                                 const uint32_t height,
                                 const uint32_t depth,
                                 const PixelFormat pixel_format,
                                 const void* pixel_data,
                                 const uint32_t x_offset,
                                 const uint32_t y_offset,
                                 const uint32_t z_offset) {
  // TODO(croot): check that the pixel format/type of the data is compatible with
  // the internal format of the GLTexture2dArray

  RUNTIME_EX_ASSERT(num_samples_ == 1,
                    "Cannot copy pixels from to a multi-sampled 2d texture array");

  RUNTIME_EX_ASSERT(x_offset + width <= width_,
                    "Invalid dimensions - the xoffset + width (" +
                        std::to_string(x_offset) + " + " + std::to_string(width) +
                        ") > width of the 2d texture array (" + std::to_string(width_) +
                        ")");

  RUNTIME_EX_ASSERT(y_offset + height <= height_,
                    "Invalid dimensions - the yoffset + height (" +
                        std::to_string(y_offset) + " + " + std::to_string(height) +
                        ") > height of the 2d texture array (" + std::to_string(height_) +
                        ")");

  RUNTIME_EX_ASSERT(z_offset + depth <= depth_,
                    "Invalid dimensions - the zoffset + depth (" +
                        std::to_string(z_offset) + " + " + std::to_string(depth) +
                        ") > depth of the 2d texture array (" + std::to_string(depth_) +
                        ")");

  // TODO(croot): do something to verify that the pixel format uploaded matches that of
  // the internal texture?

  // TODO(croot): support mipmaps
  // TODO(croot): support byte offset into pbo data?

  CHECK(target_ == GL_TEXTURE_2D_ARRAY);
  GLint curr_tex;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &curr_tex));
  MAPD_CHECK_GL_ERROR(glBindTexture(target_, texture_array_id_));

  const auto& gl_pixel_format = pixelFormatToGLEnum(pixel_format);
  MAPD_CHECK_GL_ERROR(glTexSubImage3D(target_,
                                      0,
                                      x_offset,
                                      y_offset,
                                      z_offset,
                                      width,
                                      height,
                                      depth,
                                      gl_pixel_format.pixel_format,
                                      gl_pixel_format.pixel_type,
                                      pixel_data));

  if (curr_tex != static_cast<GLint>(texture_array_id_)) {
    // now reset the context bound state back
    MAPD_CHECK_GL_ERROR(glBindTexture(target_, curr_tex));
  }
}

void GLTexture2dArray::setPixelsAtIndex(const int32_t index,
                                        const uint32_t width,
                                        const uint32_t height,
                                        const PixelFormat pixel_format,
                                        const void* pixel_data,
                                        const uint32_t start_x,
                                        const uint32_t start_y) {
  // TODO(croot): check that the pixel format/type of the pbo is compatible with
  // the internal format of the GLTexture2dArray

  RUNTIME_EX_ASSERT(index < static_cast<int32_t>(depth_),
                    "Invalid index " + std::to_string(index) +
                        ". The texture array only has " + std::to_string(depth_) +
                        " textures.");
  RUNTIME_EX_ASSERT(num_samples_ == 1,
                    "Cannot copy pixels from to a multi-sampled 2d texture array");

  auto my_width = getWidth();
  auto my_height = getHeight();
  RUNTIME_EX_ASSERT(
      start_x < my_width && start_x + width <= my_width && start_y < my_height &&
          start_y + height <= my_height,
      "The area of pixels to set: " + std::to_string(width) + "x" +
          std::to_string(height) + " starting at [" + std::to_string(start_x) + ", " +
          std::to_string(start_y) +
          "] extends beyond the bounds of the textures in the GLTexture2dArray: " +
          std::to_string(my_width) + "x" + std::to_string(my_height) + ".");

  // TODO(croot): do something to verify that the pixel format uploaded matches that of
  // the internal texture?

  // TODO(croot): support mipmaps
  // TODO(croot): support byte offset into pbo data?

  CHECK(target_ == GL_TEXTURE_2D_ARRAY);
  GLint curr_tex;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &curr_tex));
  MAPD_CHECK_GL_ERROR(glBindTexture(target_, texture_array_id_));

  const auto& gl_pixel_format = pixelFormatToGLEnum(pixel_format);
  if (index < 0) {
    for (uint32_t i = 0; i < depth_; ++i) {
      MAPD_CHECK_GL_ERROR(glTexSubImage3D(target_,
                                          0,
                                          start_x,
                                          start_y,
                                          i,
                                          width,
                                          height,
                                          1,
                                          gl_pixel_format.pixel_format,
                                          gl_pixel_format.pixel_type,
                                          pixel_data));
    }
  } else {
    MAPD_CHECK_GL_ERROR(glTexSubImage3D(target_,
                                        0,
                                        start_x,
                                        start_y,
                                        index,
                                        width,
                                        height,
                                        1,
                                        gl_pixel_format.pixel_format,
                                        gl_pixel_format.pixel_type,
                                        pixel_data));
  }

  if (curr_tex != static_cast<GLint>(texture_array_id_)) {
    // now reset the context bound state back
    MAPD_CHECK_GL_ERROR(glBindTexture(target_, curr_tex));
  }
}

void GLTexture2dArray::getPixels(const PixelFormat pixel_format,
                                 void* pixel_data,
                                 const uint64_t buffer_size) {
  // TODO(croot): check that the pixel format/type compatible with
  // the internal format of the GLTexture2dArray

  // TODO(croot): should we templatize this function so that the pixelFormat/type are
  // implied? Doing so could also indicate size. Otherwise it's up to the user
  // here to make sure pixelData is properly allocated to handle the pixel transfer.
  // If not, a crash will likely ensue.
  auto expected_buffer_size =
      width_ * height_ * depth_ * pixelFormatDataSize(pixel_format);
  CHECK(buffer_size == expected_buffer_size);

  // TODO(croot): Should we take into account GL_PACK_ALIGNMENT parameters?
  RUNTIME_EX_ASSERT(num_samples_ == 1,
                    "Cannot get pixels from a multi-sampled 2d texture");

  CHECK(target_ == GL_TEXTURE_2D_ARRAY);

  const auto& gl_pixel_format = pixelFormatToGLEnum(pixel_format);

  GLint curr_tex;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &curr_tex));
  MAPD_CHECK_GL_ERROR(glBindTexture(target_, texture_array_id_));
  MAPD_CHECK_GL_ERROR(glGetTexImage(
      target_, 0, gl_pixel_format.pixel_format, gl_pixel_format.pixel_type, pixel_data));

  if (curr_tex != static_cast<GLint>(texture_array_id_)) {
    // now reset the context bound state back
    MAPD_CHECK_GL_ERROR(glBindTexture(target_, curr_tex));
  }
}

}  // namespace GL
}  // namespace GfxDriver
