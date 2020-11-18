#include "GfxDriver/Drivers/GL/Resources/GLPixelBuffer2d.h"

#include <glbinding-aux/types_to_string.h>
#include <glbinding/gl/functions.h>
#include <cstring>
#include <sstream>

#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/Resources/Enums.h"
#include "GfxDriver/RenderError.h"
#include "GfxDriver/Resources/Buffer.h"
#include "Shared/scope.h"

namespace gfx {
namespace GL {

GLPixelBuffer2d::GLPixelBuffer2d(resource_ptr<Buffer> buffer,
                                 uint32_t width,
                                 uint32_t height,
                                 const PixelFormat pixel_format,
                                 void* data)
    : PixelBuffer2d(std::move(buffer), width, height, pixel_format, data) {}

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
    CHECK_GL_ERROR(gl::glUnmapNamedBuffer(resource_handle));
  };

  void* ptr = CHECK_GL_ERROR(gl::glMapNamedBuffer(resource_handle, gl::GL_READ_ONLY));

  RUNTIME_EX_ASSERT(ptr != nullptr,
                    "Cannot map pixel buffer due to error: " + getGLErrorStr());

  std::memcpy(data, ptr, width * height * pixelFormatDataSize(pixel_format));
}

}  // namespace GL
}  // namespace gfx
