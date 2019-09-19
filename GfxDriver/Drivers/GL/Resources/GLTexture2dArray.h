#pragma once

#include "GfxDriver/Drivers/GL/Resources/GLResource.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/Resources/Texture2dArray.h"
#include "GfxDriver/Types.h"

#include <vector>

namespace GfxDriver {

class Texture2d;

namespace GL {

class GLTexture2dArray : public Texture2dArray {
 public:
  explicit GLTexture2dArray(const DeviceContext& device_ctx,
                            uint32_t width,
                            uint32_t height,
                            uint32_t depth,
                            PixelFormat pixel_format,
                            uint32_t num_samples = 1,
                            TextureSamplerState sampler_state = TextureSamplerState());
  ~GLTexture2dArray() override;
  GLTexture2dArray() = delete;

  ResourceHandle getResourceHandle() const final { return texture_array_id_; }

  // TODO (scb) remove getTarget. This is only called by GLShader
  // see note there.
  gl::GLenum getTarget() const;

  uint32_t getWidth() const { return width_; }
  uint32_t getHeight() const { return height_; }
  uint32_t getDepth() const { return depth_; }
  gl::GLenum getInternalFormat() const {
    return pixelFormatToGLEnum(pixel_format_).internal_format;
  }
  PixelFormat getPixelFormat() const { return pixel_format_; }
  uint32_t getNumSamples() const { return num_samples_; }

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
                   const uint32_t start_x,
                   const uint32_t start_y,
                   const uint32_t width,
                   const uint32_t height,
                   const PixelFormat pixel_format,
                   const void* pixel_data = nullptr) final;

  void setPixels(const uint32_t width,
                 const uint32_t height,
                 const uint32_t depth,
                 const PixelFormat pixel_format,
                 const void* pixel_data,
                 const uint32_t start_x = 0,
                 const uint32_t start_y = 0,
                 const uint32_t start_z = 0) final;

  void setPixelsAtIndex(const int32_t index,
                        const uint32_t width,
                        const uint32_t height,
                        const PixelFormat pixel_format,
                        const void* pixel_data,
                        const uint32_t start_x = 0,
                        const uint32_t start_y = 0) override;

  void getPixels(const PixelFormat pixel_format,
                 void* pixel_data,
                 const uint64_t buffer_size) override;

 private:
  void initResource() override;
  void cleanupResourceBase() final;
  void validateTexture(Texture2d* texture);
  void makeEmpty() final;
  void rebuild(uint32_t width, uint32_t height, uint32_t depth);

  gl::GLuint texture_array_id_;
  gl::GLenum target_;
};

}  // namespace GL
}  // namespace GfxDriver
