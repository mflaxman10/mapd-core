#ifndef RENDERING_GL_RESOURCES_GLPIXELBUFFER2D_H_
#define RENDERING_GL_RESOURCES_GLPIXELBUFFER2D_H_

#include "GLBaseBuffer.h"

namespace Rendering {
namespace GL {
namespace Resources {

class GLPixelBuffer2d : public GLBaseBuffer {
 public:
  ~GLPixelBuffer2d();

  size_t getWidth() const { return _width; }
  size_t getHeight() const { return _height; }
  gl::GLenum getPixelFormat() const { return _pixelFormat; }
  gl::GLenum getPixelType() const { return _pixelType; }

  void resize(size_t width, size_t height, gl::GLvoid* data = nullptr);

  void readPixels(size_t width, size_t height, gl::GLenum dataType, gl::GLvoid* data);

 private:
  explicit GLPixelBuffer2d(const RendererWkPtr& rendererPtr,
                           size_t width,
                           size_t height,
                           // gl::GLenum internalFormat,
                           gl::GLenum pixelFormat,
                           gl::GLenum pixelType,
                           BufferAccessType accessType = BufferAccessType::READ,
                           BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC);

  explicit GLPixelBuffer2d(const RendererWkPtr& rendererPtr,
                           size_t width,
                           size_t height,
                           gl::GLenum pixelFormat,
                           gl::GLenum pixelType,
                           gl::GLvoid* data,
                           BufferAccessType accessType = BufferAccessType::READ,
                           BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC);

  void _makeEmpty() final;

  size_t _width;
  size_t _height;
  // gl::GLenum _internalFormat;
  gl::GLenum _pixelFormat;
  gl::GLenum _pixelType;

  friend class ::Rendering::GL::GLResourceManager;
};

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_RESOURCES_GLPIXELBUFFER2D_H_
