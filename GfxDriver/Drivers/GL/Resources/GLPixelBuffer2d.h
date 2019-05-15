#ifndef GFXDRIVER_GL_RESOURCES_GLPIXELBUFFER2D_H_
#define GFXDRIVER_GL_RESOURCES_GLPIXELBUFFER2D_H_

#include "GLBaseBuffer.h"

#include <GfxDriver/Enums.h>

namespace GfxDriver {
namespace GL {

/*
  PixelBuffers are only used to read back pixels from the gpu (pixel pack buffer).
  Ultimately this class will be subsumed by a more general purpose StagingBuffer
  class, with PBOs being the OpenGL implementation for asynchronous pixel data
  transfer. For now we'll keep things as simple as possible for our current usage.
*/
class GLPixelBuffer2d : public GLBaseBuffer {
 public:
  ~GLPixelBuffer2d() override;

  uint32_t getWidth() const { return _width; }
  uint32_t getHeight() const { return _height; }
  gl::GLenum getPixelBufferType() const { return gl::GL_PIXEL_PACK_BUFFER; }
  PixelFormat getPixelFormat() const { return _pixelFormat; }

  void resize(uint32_t width, uint32_t height, gl::GLvoid* data = nullptr);

  void readPixels(uint32_t width,
                  uint32_t height,
                  const PixelFormat pixelFormat,
                  gl::GLvoid* data);

 private:
  explicit GLPixelBuffer2d(const DeviceContext& deviceCtx,
                           uint32_t width,
                           uint32_t height,
                           const PixelFormat pixelFormat,
                           gl::GLvoid* data = nullptr,
                           BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic);

  void _makeEmpty() final;

  uint32_t _width;
  uint32_t _height;
  PixelFormat _pixelFormat;

  friend class ::GfxDriver::GL::GLResourceManager;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLPIXELBUFFER2D_H_
