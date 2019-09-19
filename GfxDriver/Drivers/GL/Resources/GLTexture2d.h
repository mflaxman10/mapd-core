#pragma once

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

#include "GfxDriver/Drivers/GL/Resources/GLResource.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/Resources/Texture2d.h"
#include "GfxDriver/Types.h"

namespace GfxDriver {
namespace GL {

class GLTexture2d : public Texture2d {
 public:
  explicit GLTexture2d(const DeviceContext& device_ctx,
                       uint32_t width,
                       uint32_t height,
                       PixelFormat pixel_format,
                       uint32_t num_samples = 1,
                       TextureSamplerState sampler_state = TextureSamplerState(),
                       const void* pixel_data = nullptr);
  ~GLTexture2d() override;
  GLTexture2d() = delete;

  gl::GLenum getInternalFormat() const {
    return pixelFormatToGLEnum(pixel_format_).internal_format;
  }

  // TODO (scb) remove getTarget. This is only called by GLShader
  // see note there.
  gl::GLenum getTarget() const;

  ResourceHandle getResourceHandle() const final { return texture_id_; }

  void clear(const PixelFormat pixelFormat, const void* pixel_data = nullptr) final;
  void clearRegion(const uint32_t start_x,
                   const uint32_t start_y,
                   const uint32_t width,
                   const uint32_t height,
                   const PixelFormat pixel_format,
                   const void* pixel_data = nullptr) final;

  void resize(const uint32_t width, const uint32_t height) final;

  void setPixels(const uint32_t width,
                 const uint32_t height,
                 const PixelFormat pixel_format,
                 const void* pixel_data,
                 const uint32_t start_x = 0,
                 const uint32_t start_y = 0) final;

  void getPixels(const PixelFormat pixel_format,
                 void* pixel_data,
                 const uint64_t buffer_size) override;

  void getPixels(const uint32_t width,
                 const uint32_t height,
                 const PixelFormat pixel_format,
                 void* pixel_data,
                 const uint64_t buffer_size,
                 const uint32_t start_x = 0,
                 const uint32_t start_y = 0) final;

 private:
  void initResource(const void* pixel_data) final;
  void cleanupResourceBase() final;
  void makeEmpty() final;

  gl::GLuint texture_id_;
  gl::GLenum target_;
};

}  // namespace GL
}  // namespace GfxDriver
