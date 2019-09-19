#include "GfxDriver/Drivers/GL/Resources/GLPixelBuffer2d.h"

#include <glbinding-aux/types_to_string.h>
#include <glbinding/gl/functions.h>
#include <cstring>
#include <sstream>

#include "GfxDriver/Drivers/GL/GLUtility.h"
#include "GfxDriver/Drivers/GL/MapDGL.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

GLPixelBuffer2d::GLPixelBuffer2d(const DeviceContext& device_ctx,
                                 uint32_t width,
                                 uint32_t height,
                                 const PixelFormat pixel_format,
                                 GLvoid* data,
                                 BufferAccessFreq access_freq)
    : GLBaseBuffer(device_ctx,
                   ResourceType::kPixelBuffer,
                   BufferType::kPixelBuffer,
                   GL_PIXEL_PACK_BUFFER,
                   GL_PIXEL_PACK_BUFFER_BINDING,
                   BufferAccessType::kHostVisible,
                   access_freq)
    , width_(width)
    , height_(height)
    , pixel_format_(pixel_format) {
  RUNTIME_EX_ASSERT(
      width > 0 && height > 0,
      "Invalid dimensions for the 2d pixel buffer:" + std::to_string(width) + "x" +
          std::to_string(height) + ". Dimensions must be > 0");
  create(data,
         width * height * pixelTypeSize(pixelFormatToGLEnum(pixel_format_).pixel_type));
}

GLPixelBuffer2d::~GLPixelBuffer2d() {
  cleanupResource();
}

void GLPixelBuffer2d::makeEmpty() {
  GLBaseBuffer::makeEmpty();
  width_ = 0;
  height_ = 0;
}

void GLPixelBuffer2d::resize(uint32_t width, uint32_t height, GLvoid* data) {
  if (width != width_ || height != height_) {
    RUNTIME_EX_ASSERT(width > 0 && height > 0,
                      "Invalid dimensions " + std::to_string(width) + "x" +
                          std::to_string(height) +
                          " for the texture. Dimensions must be > 0");

    rebuild(
        data,
        width * height * pixelTypeSize(pixelFormatToGLEnum(pixel_format_).pixel_type));

    width_ = width;
    height_ = height;
  }
}

void GLPixelBuffer2d::readPixels(uint32_t width,
                                 uint32_t height,
                                 const PixelFormat pixel_format,
                                 GLvoid* data) {
  validateUsability(__FILE__, __LINE__);

  CHECK(pixel_format_ == pixel_format);

  RUNTIME_EX_ASSERT(
      width == width_ && height == height_,
      "Invalid dimensions of data buffer to read pixels into. The data buffer is " +
          std::to_string(width) + "x" + std::to_string(height) +
          ", but the pixel buffer is " + std::to_string(width_) +
          std::to_string(height_));

  void* ptr = MAPD_CHECK_GL_ERROR(glMapNamedBuffer(resource_handle_, GL_READ_ONLY));

  RUNTIME_EX_ASSERT(ptr != nullptr,
                    "Cannot map pixel buffer due to error: " + getGLErrorStr());

  std::memcpy(
      data,
      ptr,
      width * height * pixelTypeSize(pixelFormatToGLEnum(pixel_format).pixel_type));

  MAPD_CHECK_GL_ERROR(glUnmapNamedBuffer(resource_handle_));
}

}  // namespace GL
}  // namespace GfxDriver
