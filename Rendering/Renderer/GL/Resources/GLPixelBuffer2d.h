#ifndef RENDERING_GL_RESOURCES_GLPIXELBUFFER2D_H_
#define RENDERING_GL_RESOURCES_GLPIXELBUFFER2D_H_

#include "GLBaseBuffer.h"

namespace Rendering {
namespace GL {
namespace Resources {

/*
  PixelBuffers are only used to read back pixels from the gpu (pixel pack buffer).
  Ultimately this class will be subsumed by a more general purpose StagingBuffer
  class, with PBOs being the OpenGL implementation for asynchronous pixel data
  transfer. For now we'll keep things as simple as possible for our current usage.
*/
class GLPixelBuffer2d : public GLBaseBuffer {
 public:
  ~GLPixelBuffer2d();

  uint32_t getWidth() const { return _width; }
  uint32_t getHeight() const { return _height; }
  gl::GLenum getPixelBufferType() const { return gl::GL_PIXEL_PACK_BUFFER; }
  gl::GLenum getPixelFormat() const { return _pixelFormat; }
  gl::GLenum getPixelType() const { return _pixelType; }

  void resize(uint32_t width, uint32_t height, gl::GLvoid* data = nullptr);

  void readPixels(uint32_t width, uint32_t height, gl::GLenum dataType, gl::GLvoid* data);

 private:
  explicit GLPixelBuffer2d(const RendererWkPtr& rendererPtr,
                           uint32_t width,
                           uint32_t height,
                           gl::GLenum pixelFormat,
                           gl::GLenum pixelType,
                           gl::GLvoid* data = nullptr,
                           BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC);

  void _makeEmpty() final;

  uint32_t _width;
  uint32_t _height;
  gl::GLenum _pixelFormat;
  gl::GLenum _pixelType;

  friend class ::Rendering::GL::GLResourceManager;
};

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_RESOURCES_GLPIXELBUFFER2D_H_
