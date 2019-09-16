#include "GLPixelBuffer2d.h"
#include <glbinding-aux/types_to_string.h>
#include <glbinding/gl/functions.h>
#include <cstring>
#include <sstream>
#include "../GLUtility.h"
#include "../MapDGL.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

GLPixelBuffer2d::GLPixelBuffer2d(const DeviceContext& deviceCtx,
                                 uint32_t width,
                                 uint32_t height,
                                 const PixelFormat pixelFormat,
                                 GLvoid* data,
                                 BufferAccessFreq accessFreq)
    : GLBaseBuffer(deviceCtx,
                   ResourceType::kPixelBuffer,
                   BufferType::kPixelBuffer,
                   GL_PIXEL_PACK_BUFFER,
                   GL_PIXEL_PACK_BUFFER_BINDING,
                   BufferAccessType::kHostVisible,
                   accessFreq)
    , _width(width)
    , _height(height)
    , _pixelFormat(pixelFormat) {
  RUNTIME_EX_ASSERT(
      width > 0 && height > 0,
      "Invalid dimensions for the 2d pixel buffer:" + std::to_string(width) + "x" +
          std::to_string(height) + ". Dimensions must be > 0");
  create(data,
         width * height * pixelTypeSize(pixelFormatToGLEnum(_pixelFormat).pixelType));
}

GLPixelBuffer2d::~GLPixelBuffer2d() {
  cleanupResource();
}

void GLPixelBuffer2d::_makeEmpty() {
  GLBaseBuffer::_makeEmpty();
  _width = 0;
  _height = 0;
}

void GLPixelBuffer2d::resize(uint32_t width, uint32_t height, GLvoid* data) {
  if (width != _width || height != _height) {
    RUNTIME_EX_ASSERT(width > 0 && height > 0,
                      "Invalid dimensions " + std::to_string(width) + "x" +
                          std::to_string(height) +
                          " for the texture. Dimensions must be > 0");

    rebuild(data,
            width * height * pixelTypeSize(pixelFormatToGLEnum(_pixelFormat).pixelType));

    _width = width;
    _height = height;
  }
}

void GLPixelBuffer2d::readPixels(uint32_t width,
                                 uint32_t height,
                                 const PixelFormat pixelFormat,
                                 GLvoid* data) {
  validateUsability(__FILE__, __LINE__);

  CHECK(_pixelFormat == pixelFormat);

  RUNTIME_EX_ASSERT(
      width == _width && height == _height,
      "Invalid dimensions of data buffer to read pixels into. The data buffer is " +
          std::to_string(width) + "x" + std::to_string(height) +
          ", but the pixel buffer is " + std::to_string(_width) +
          std::to_string(_height));

  void* ptr = MAPD_CHECK_GL_ERROR(glMapNamedBuffer(resource_handle_, GL_READ_ONLY));

  RUNTIME_EX_ASSERT(ptr != nullptr,
                    "Cannot map pixel buffer due to error: " + getGLErrorStr());

  std::memcpy(data,
              ptr,
              width * height * pixelTypeSize(pixelFormatToGLEnum(pixelFormat).pixelType));

  MAPD_CHECK_GL_ERROR(glUnmapNamedBuffer(resource_handle_));
}

}  // namespace GL
}  // namespace GfxDriver
