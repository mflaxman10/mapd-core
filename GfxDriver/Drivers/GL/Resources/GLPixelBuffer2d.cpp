#include "GfxDriver/Drivers/GL/Resources/GLPixelBuffer2d.h"

#include <glbinding-aux/types_to_string.h>
#include <glbinding/gl/functions.h>
#include <cstring>
#include <sstream>

#include "GfxDriver/Drivers/GL/GLUtility.h"
#include "GfxDriver/Drivers/GL/MapDGL.h"
#include "GfxDriver/Drivers/GL/Resources/Enums.h"
#include "GfxDriver/RenderError.h"
#include "GfxDriver/Resources/Buffer.h"
#include "Shared/scope.h"

namespace GfxDriver {
namespace GL {

GLPixelBuffer2d::GLPixelBuffer2d(resource_ptr<Buffer> buffer,
                                 uint32_t width,
                                 uint32_t height,
                                 const PixelFormat pixel_format,
                                 void* data)
    : BufferWrapper(std::move(buffer))
    , width_(width)
    , height_(height)
    , pixel_format_(pixel_format) {
  RUNTIME_EX_ASSERT(
      width > 0 && height > 0,
      "Invalid dimensions for the 2d pixel buffer:" + std::to_string(width) + "x" +
          std::to_string(height) + ". Dimensions must be > 0");
  BufferWrapper::create(
      data,
      width * height * pixelTypeSize(pixelFormatToGLEnum(pixel_format_).pixel_type));
}

GLPixelBuffer2d::~GLPixelBuffer2d() {
  BufferWrapper::cleanupResource();
}

void GLPixelBuffer2d::makeEmpty() {
  BufferWrapper::makeEmpty();
  width_ = 0;
  height_ = 0;
}

void GLPixelBuffer2d::resize(uint32_t width, uint32_t height, void* data) {
  if (width != width_ || height != height_) {
    RUNTIME_EX_ASSERT(width > 0 && height > 0,
                      "Invalid dimensions " + std::to_string(width) + "x" +
                          std::to_string(height) +
                          " for the texture. Dimensions must be > 0");

    BufferWrapper::rebuild(
        data,
        width * height * pixelTypeSize(pixelFormatToGLEnum(pixel_format_).pixel_type));

    width_ = width;
    height_ = height;
  }
}

void GLPixelBuffer2d::readPixels(uint32_t width,
                                 uint32_t height,
                                 const PixelFormat pixel_format,
                                 void* data) {
  BufferWrapper::validateUsability(__FILE__, __LINE__);

  CHECK(pixel_format_ == pixel_format);

  RUNTIME_EX_ASSERT(
      width == width_ && height == height_,
      "Invalid dimensions of data buffer to read pixels into. The data buffer is " +
          std::to_string(width) + "x" + std::to_string(height) +
          ", but the pixel buffer is " + std::to_string(width_) +
          std::to_string(height_));

  auto resource_handle = getResourceHandle();

  ScopeGuard unmap = [resource_handle] {
    MAPD_CHECK_GL_ERROR(gl::glUnmapNamedBuffer(resource_handle));
  };

  void* ptr =
      MAPD_CHECK_GL_ERROR(gl::glMapNamedBuffer(resource_handle, gl::GL_READ_ONLY));

  RUNTIME_EX_ASSERT(ptr != nullptr,
                    "Cannot map pixel buffer due to error: " + getGLErrorStr());

  std::memcpy(
      data,
      ptr,
      width * height * pixelTypeSize(pixelFormatToGLEnum(pixel_format).pixel_type));
}

}  // namespace GL
}  // namespace GfxDriver
