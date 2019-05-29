#ifndef GFXDRIVER_GL_RESOURCES_GLTEXTURE2DARRAY_H_
#define GFXDRIVER_GL_RESOURCES_GLTEXTURE2DARRAY_H_

#include "../Types.h"
#include "GLResource.h"
#include "Types.h"

#include <GfxDriver/Resources/Texture2dArray.h>
#include <GfxDriver/Types.h>

#include <vector>

using ::GfxDriver::TextureSamplerState;

namespace GfxDriver {

class Texture2d;

namespace GL {

class GLTexture2dArray : public Texture2dArray {
 public:
  explicit GLTexture2dArray(const DeviceContext& deviceCtx,
                            uint32_t width,
                            uint32_t height,
                            uint32_t depth,
                            PixelFormat pixelFormat,
                            uint32_t numSamples = 1,
                            TextureSamplerState samplerState = TextureSamplerState());
  ~GLTexture2dArray() override;
  GLTexture2dArray() = delete;

  ResourceHandle getResourceHandle() const final { return _textureArrayId; }

  // TODO (scb) remove getTarget. This is only called by GLShader
  // see note there.
  gl::GLenum getTarget() const;

  uint32_t getWidth() const { return _width; }
  uint32_t getHeight() const { return _height; }
  uint32_t getDepth() const { return _depth; }
  gl::GLenum getInternalFormat() const {
    return pixelFormatToGLEnum(_pixelFormat).internalFormat;
  }
  PixelFormat getPixelFormat() const { return _pixelFormat; }
  uint32_t getNumSamples() const { return _numSamples; }

  // NOTE: cannot resize a texture array after it's been initialized.
  // It is considered immutable after creation.
  // See: https://www.opengl.org/wiki/GLAPI/glTexStorage3D#Description
  // So a resize will result in an entirely new object internally
  // and therefore invalidate anything currently being stored
  void resize(const uint32_t depth) final;
  void resize(const uint32_t width, const uint32_t height) final;
  void resize(const uint32_t width, const uint32_t height, const uint32_t depth) final;

  void clear(const PixelFormat pixelFormat, const void* pixelData = nullptr) final;

  // set arrayIdx to -1 to clear the subregion in all array textures
  void clearRegion(const int32_t index,
                   const uint32_t startx,
                   const uint32_t starty,
                   const uint32_t width,
                   const uint32_t height,
                   const PixelFormat pixelFormat,
                   const void* pixelData = nullptr) final;

  void setPixels(const uint32_t width,
                 const uint32_t height,
                 const uint32_t depth,
                 const PixelFormat pixelFormat,
                 const void* pixelData,
                 const uint32_t startx = 0,
                 const uint32_t starty = 0,
                 const uint32_t startz = 0) final;

  void setPixelsAtIndex(const int32_t index,
                        const uint32_t width,
                        const uint32_t height,
                        const PixelFormat pixelFormat,
                        const void* pixelData,
                        const uint32_t startx = 0,
                        const uint32_t starty = 0) override;

  void getPixels(const PixelFormat pixelFormat,
                 void* pixelData,
                 const uint64_t bufferSize) override;

 private:
  void _initResource() override;
  void _cleanupResource() final;
  void _validateTexture(Texture2d* texture);
  void _makeEmpty() final;
  void _rebuild(uint32_t width, uint32_t height, uint32_t depth);

  gl::GLuint _textureArrayId;
  gl::GLenum _target;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLTEXTURE2DARRAY_H_
