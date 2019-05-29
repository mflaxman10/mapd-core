#ifndef GFXDRIVER_GL_RESOURCES_GLTEXTURE2D_H_
#define GFXDRIVER_GL_RESOURCES_GLTEXTURE2D_H_

#include "../Types.h"
#include "GLResource.h"
#include "Types.h"

#include <GfxDriver/Resources/Texture2d.h>
#include <GfxDriver/Types.h>

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

using ::GfxDriver::TextureSamplerState;

namespace GfxDriver {
namespace GL {

class GLTexture2d : public Texture2d {
 public:
  explicit GLTexture2d(const DeviceContext& deviceCtx,
                       uint32_t width,
                       uint32_t height,
                       PixelFormat pixelFormat,
                       uint32_t numSamples = 1,
                       TextureSamplerState samplerState = TextureSamplerState(),
                       const void* pixelData = nullptr);
  ~GLTexture2d() override;
  GLTexture2d() = delete;

  gl::GLenum getInternalFormat() const {
    return pixelFormatToGLEnum(_pixelFormat).internalFormat;
  }

  // TODO (scb) remove getTarget. This is only called by GLShader
  // see note there.
  gl::GLenum getTarget() const;

  ResourceHandle getResourceHandle() const final { return _textureId; }

  void clear(const PixelFormat pixelFormat, const void* pixelData = nullptr) final;
  void clearRegion(const uint32_t startx,
                   const uint32_t starty,
                   const uint32_t width,
                   const uint32_t height,
                   const PixelFormat pixelFormat,
                   const void* pixelData = nullptr) final;

  void resize(const uint32_t width, const uint32_t height) final;

  void setPixels(const uint32_t width,
                 const uint32_t height,
                 const PixelFormat pixelFormat,
                 const void* pixelData,
                 const uint32_t startx = 0,
                 const uint32_t starty = 0) final;

  void getPixels(const PixelFormat pixelFormat,
                 void* pixelData,
                 const uint64_t bufferSize) override;

  void getPixels(const uint32_t width,
                 const uint32_t height,
                 const PixelFormat pixelFormat,
                 void* pixelData,
                 const uint64_t bufferSize,
                 const uint32_t startx = 0,
                 const uint32_t starty = 0) final;

 private:
  void _initResource(const void* pixelData) final;
  void _cleanupResource() final;
  void _makeEmpty() final;

  gl::GLuint _textureId;
  gl::GLenum _target;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLTEXTURE2D_H_
