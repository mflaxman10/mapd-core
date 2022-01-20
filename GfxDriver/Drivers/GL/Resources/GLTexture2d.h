#pragma once

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

#include "GfxDriver/Drivers/GL/Resources/GLResource.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/Resources/Texture.h"
#include "GfxDriver/Types.h"

namespace gfx {
namespace GL {

class GLTexture2d : public Texture {
 public:
  explicit GLTexture2d(const DeviceContext& device_ctx,
                       std::string_view resource_tracking_string,
                       uint32_t width,
                       uint32_t height,
                       PixelFormat pixel_format,
                       uint32_t num_samples = 1,
                       TextureSamplerState sampler_state = TextureSamplerState(),
                       const void* pixel_data = nullptr);
  ~GLTexture2d() override;
  GLTexture2d() = delete;

  gl::GLenum getTarget() const;

  ResourceHandle getResourceHandle() const final { return texture_id_; }
  uint64_t getGpuAllocationSize() const final;

  void clearPixels() final;

  void resize(const uint32_t width, const uint32_t height, const uint32_t depth) final;

  void setPixels(const uint32_t width,
                 const uint32_t height,
                 const uint32_t depth,
                 const PixelFormat pixel_format,
                 const void* pixel_data) final;

  void getPixels(const uint32_t width,
                 const uint32_t height,
                 const uint32_t depth,
                 const PixelFormat pixel_format,
                 void* pixel_data,
                 const uint64_t buffer_size) const override;

  ViewCreateResult createView(const uint32_t view_id,
                              const PixelFormat pixel_format) final {
    CHECK(false);
    return {0u, false};
  }
  bool destroyView(const uint32_t) final {
    CHECK(false);
    return false;
  }
  bool hasView(const uint32_t) const final {
    CHECK(false);
    return false;
  }
  ResourceHandle getViewHandle(const uint32_t) const final {
    CHECK(false);
    return 0u;
  }
  PixelFormat getViewPixelFormat(const uint32_t) const final {
    CHECK(false);
    return PixelFormat::kCOUNT;
  }

 private:
  void initResource(const void* pixel_data) final;
  void cleanupResourceBase() final;
  void makeEmpty() final;

  gl::GLuint texture_id_;
  gl::GLenum target_;
};

}  // namespace GL
}  // namespace gfx
