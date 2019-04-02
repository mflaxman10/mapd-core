#ifndef GFXDRIVER_GL_RESOURCES_GLTEXTURE2D_H_
#define GFXDRIVER_GL_RESOURCES_GLTEXTURE2D_H_

#include "../Types.h"
#include "GLResource.h"
#include "Types.h"

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

namespace GfxDriver {
namespace GL {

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
  ~GLTexture2d() override;

  gl::GLuint getId() const final { return _textureId; }

  uint32_t getWidth() const { return _width; }
  uint32_t getHeight() const { return _height; }
  gl::GLenum getInternalFormat() const { return _internalFormat; }
  gl::GLenum getPixelFormat() const { return _pixelFormat; }
  gl::GLenum getPixelType() const { return _pixelType; }
  uint32_t getNumSamples() const { return _numSamples; }

  // TODO (scb) remove getTarget. This is only called by GLShader
  // see note there.
  gl::GLenum getTarget() const;

  GLTexture2dSampleProps getSamplingProps() const { return _sampleProps; }

  void clear(void* pixelData = nullptr);

  void clearRegion(const uint32_t startx,
                   const uint32_t starty,
                   const uint32_t width,
                   const uint32_t height,
                   void* pixelData = nullptr);

  void resize(const uint32_t width, const uint32_t height);

  void uploadPixelsToTexture(const uint32_t width,
                             const uint32_t height,
                             const gl::GLenum pixelFormat,
                             const gl::GLenum pixelType,
                             const gl::GLvoid* pixelData,
                             const uint32_t startx = 0,
                             const uint32_t starty = 0);

  void getPixels(const gl::GLenum pixelFormat,
                 const gl::GLenum pixelType,
                 gl::GLvoid* pixelData);

  void getPixels(const uint32_t width,
                 const uint32_t height,
                 const gl::GLenum pixelFormat,
                 const gl::GLenum pixelType,
                 gl::GLvoid* pixelData,
                 const gl::GLsizei bufSize,
                 const uint32_t startx = 0,
                 const uint32_t starty = 0);

 private:
  explicit GLTexture2d(
      const DeviceContext& deviceCtx,
      uint32_t width,
      uint32_t height,
      gl::GLenum internalFormat,
      gl::GLenum pixelFormat,
      gl::GLenum pixelType,
      uint32_t numSamples = 1,
      const GLTexture2dSampleProps& sampleProps = GLTexture2dSampleProps(),
      const gl::GLvoid* pixelData = nullptr);

  void _initResource(const gl::GLvoid* pixelData);
  void _cleanupResource() final;
  void _makeEmpty() final;

  uint32_t _width;
  uint32_t _height;
  gl::GLenum _internalFormat;
  gl::GLenum _pixelFormat;
  gl::GLenum _pixelType;
  GLTexture2dSampleProps _sampleProps;
  uint32_t _numSamples;

  gl::GLuint _textureId;
  gl::GLenum _target;

  friend class ::GfxDriver::GL::GLResourceManager;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLTEXTURE2D_H_
