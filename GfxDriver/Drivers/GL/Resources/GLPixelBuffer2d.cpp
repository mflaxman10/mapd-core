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

GLPixelBuffer2d::GLPixelBuffer2d(const DeviceContextWkPtr& deviceCtxPtr,
                                 uint32_t width,
                                 uint32_t height,
                                 GLenum pixelFormat,
                                 GLenum pixelType,
                                 GLvoid* data,
                                 BufferAccessFreq accessFreq)
    : GLBaseBuffer(deviceCtxPtr,
                   GLResourceType::PIXEL_BUFFER_2D,
                   GLBufferType::PIXEL_BUFFER_2D,
                   GL_PIXEL_PACK_BUFFER,
                   GL_PIXEL_PACK_BUFFER_BINDING,
                   BufferAccessType::HOST_VISIBLE,
                   accessFreq)
    , _width(width)
    , _height(height)
    , _pixelFormat(pixelFormat)
    , _pixelType(pixelType) {
  RUNTIME_EX_ASSERT(
      width > 0 && height > 0,
      "Invalid dimensions for the 2d pixel buffer:" + std::to_string(width) + "x" +
          std::to_string(height) + ". Dimensions must be > 0");
  create(data, width * height * pixelTypeSize(pixelType));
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

    rebuild(data, width * height * pixelTypeSize(_pixelType));

    _width = width;
    _height = height;
  }
}

void GLPixelBuffer2d::readPixels(uint32_t width,
                                 uint32_t height,
                                 GLenum dataType,
                                 GLvoid* data) {
  validateUsability(__FILE__, __LINE__);

  if (dataType != _pixelType) {
    std::stringstream ss1, ss2;
    ss1 << "0x" << std::hex << dataType;
    ss2 << "0x" << std::hex << _pixelType;

    THROW_RUNTIME_EX("Invalid data type for pixels: " + ss1.str() +
                     ". The pbo is of type " + ss2.str() +
                     " and can only read pixels of that type.")
  }

  RUNTIME_EX_ASSERT(
      width == _width && height == _height,
      "Invalid dimensions of data buffer to read pixels into. The data buffer is " +
          std::to_string(width) + "x" + std::to_string(height) +
          ", but the pixel buffer is " + std::to_string(_width) +
          std::to_string(_height));

  void* ptr = MAPD_CHECK_GL_ERROR(glMapNamedBuffer(_bufferId, GL_READ_ONLY));

  RUNTIME_EX_ASSERT(ptr != nullptr,
                    "Cannot map pixel buffer due to error: " + getGLErrorStr());

  std::memcpy(data, ptr, width * height * pixelTypeSize(dataType));

  MAPD_CHECK_GL_ERROR(glUnmapNamedBuffer(_bufferId));
}

}  // namespace GL
}  // namespace GfxDriver
