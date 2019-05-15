#ifndef GFXDRIVER_GL_RESOURCES_GLTEXTURE2D_H_
#define GFXDRIVER_GL_RESOURCES_GLTEXTURE2D_H_

#include "../Types.h"
#include "GLResource.h"
#include "Types.h"

#include <GfxDriver/Types.h>

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

using ::GfxDriver::TextureSamplerState;

namespace GfxDriver {
namespace GL {

class GLTexture2d : public GLResource {
 public:
  explicit GLTexture2d(const DeviceContext& deviceCtx,
                       uint32_t width,
                       uint32_t height,
                       PixelFormat pixelFormat,
                       uint32_t numSamples = 1,
                       TextureSamplerState samplerState = TextureSamplerState(),
                       const gl::GLvoid* pixelData = nullptr);
  ~GLTexture2d() override;

  gl::GLuint getId() const final { return _textureId; }

  uint32_t getWidth() const { return _width; }
  uint32_t getHeight() const { return _height; }
  gl::GLenum getInternalFormat() const {
    return pixelFormatToGLEnum(_pixelFormat).internalFormat;
  }
  PixelFormat getPixelFormat() const { return _pixelFormat; }
  uint32_t getNumSamples() const { return _numSamples; }

  // TODO (scb) remove getTarget. This is only called by GLShader
  // see note there.
  gl::GLenum getTarget() const;

  TextureSamplerState getSamplerState() const { return _samplerState; }

  void clear(const PixelFormat pixelFormat, void* pixelData = nullptr);

  void clearRegion(const uint32_t startx,
                   const uint32_t starty,
                   const uint32_t width,
                   const uint32_t height,
                   const PixelFormat pixelFormat,
                   void* pixelData = nullptr);

  void resize(const uint32_t width, const uint32_t height);

  void uploadPixelsToTexture(const uint32_t width,
                             const uint32_t height,
                             const PixelFormat pixelFormat,
                             const gl::GLvoid* pixelData,
                             const uint32_t startx = 0,
                             const uint32_t starty = 0);

  void getPixels(const PixelFormat pixelFormat, gl::GLvoid* pixelData);

  void getPixels(const uint32_t width,
                 const uint32_t height,
                 const PixelFormat pixelFormat,
                 gl::GLvoid* pixelData,
                 const gl::GLsizei bufSize,
                 const uint32_t startx = 0,
                 const uint32_t starty = 0);

 private:
  void _initResource(const gl::GLvoid* pixelData);
  void _cleanupResource() final;
  void _makeEmpty() final;

  uint32_t _width;
  uint32_t _height;
  PixelFormat _pixelFormat;
  TextureSamplerState _samplerState;
  uint32_t _numSamples;

  gl::GLuint _textureId;
  gl::GLenum _target;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLTEXTURE2D_H_
