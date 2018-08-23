#ifndef RENDERING_GL_RESOURCES_GLTEXTURE2D_H_
#define RENDERING_GL_RESOURCES_GLTEXTURE2D_H_

#include "../Types.h"
#include "GLResource.h"
#include "Types.h"

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

namespace Rendering {
namespace GL {

namespace Resources {

// TODO(croot): make this a Sampler resource object (see
// www.opengl.org/wiki/Sampler_Object)? However, would doing so mess with the
// "completeness"/"consistency" of the texture? A texture needs to be consistent (have
// texture sampling properties defined) for things like glXCopyImageSubDataNV(), for
// example.
struct GLTexture2dSampleProps {
  gl::GLenum minFilter;
  gl::GLenum magFilter;
  gl::GLenum wrapS;
  gl::GLenum wrapT;

  GLTexture2dSampleProps();
  GLTexture2dSampleProps(const gl::GLenum minFilter,
                         const gl::GLenum magFilter,
                         const gl::GLenum wrapS,
                         const gl::GLenum wrapT);
  GLTexture2dSampleProps(const GLTexture2dSampleProps& props);
  GLTexture2dSampleProps(GLTexture2dSampleProps&& props);

  bool operator==(const GLTexture2dSampleProps& rhs) const;
  bool operator!=(const GLTexture2dSampleProps& rhs) const;

  GLTexture2dSampleProps& operator=(const GLTexture2dSampleProps& rhs);

  void apply(const gl::GLenum target = gl::GL_TEXTURE_2D);
};

class GLTexture2d : public GLResource {
 public:
  ~GLTexture2d();

  gl::GLuint getId() const final { return _textureId; }

  size_t getWidth() const { return _width; }
  size_t getHeight() const { return _height; }
  gl::GLenum getInternalFormat() const { return _internalFormat; }
  gl::GLenum getPixelFormat() const { return _pixelFormat; }
  gl::GLenum getPixelType() const { return _pixelType; }
  size_t getNumSamples() const { return _numSamples; }
  gl::GLenum getTarget() const final { return _target; }
  GLTexture2dSampleProps getSamplingProps() const { return _sampleProps; }

  void clear(void* pixelData = nullptr);

  void clearRegion(const size_t startx,
                   const size_t starty,
                   const size_t width,
                   const size_t height,
                   void* pixelData = nullptr);

  void resize(size_t width, size_t height);
  void copyPixelsFromPixelBuffer(const GLPixelBuffer2dShPtr& pbo,
                                 int startx = 0,
                                 int starty = 0,
                                 int width = -1,
                                 int height = -1);

  void uploadPixelsToTexture(const size_t width,
                             const size_t height,
                             const gl::GLenum pixelFormat,
                             const gl::GLenum pixelType,
                             const gl::GLvoid* pixelData,
                             const size_t startx = 0,
                             const size_t starty = 0);

  void getPixels(const gl::GLenum pixelFormat,
                 const gl::GLenum pixelType,
                 gl::GLvoid* pixelData);

 private:
  explicit GLTexture2d(
      const RendererWkPtr& rendererPtr,
      size_t width,
      size_t height,
      gl::GLenum internalFormat,
      gl::GLenum pixelFormat,
      gl::GLenum pixelType,
      size_t numSamples = 1,
      const GLTexture2dSampleProps& sampleProps = GLTexture2dSampleProps(),
      const gl::GLvoid* pixelData = nullptr);

  void _initResource(const gl::GLvoid* pixelData);
  void _cleanupResource() final;
  void _makeEmpty() final;

  size_t _width;
  size_t _height;
  gl::GLenum _internalFormat;
  gl::GLenum _pixelFormat;
  gl::GLenum _pixelType;
  GLTexture2dSampleProps _sampleProps;
  size_t _numSamples;

  gl::GLuint _textureId;
  gl::GLenum _target;

  friend class ::Rendering::GL::GLResourceManager;
};

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_RESOURCES_GLTEXTURE2D_H_
