#pragma once

#include "GfxDriver/Drivers/GL/Resources/GLResource.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/Resources/Texture.h"
#include "GfxDriver/Types.h"

#include <vector>

namespace gfx {
namespace GL {

class GLTexture2dArray : public Texture {
 public:
  explicit GLTexture2dArray(const DeviceContext& device_ctx,
                            std::string_view resource_tracking_string,
                            uint32_t width,
                            uint32_t height,
                            uint32_t depth,
                            PixelFormat pixel_format,
                            uint32_t num_samples = 1,
                            TextureSamplerState sampler_state = TextureSamplerState());
  ~GLTexture2dArray() override;
  GLTexture2dArray() = delete;

  ResourceHandle getResourceHandle() const final { return texture_array_id_; }
  uint64_t getGpuAllocationSize() const final;

  gl::GLenum getTarget() const;

  uint32_t getWidth() const { return width_; }
  uint32_t getHeight() const { return height_; }
  uint32_t getDepth() const { return depth_; }
  PixelFormat getPixelFormat() const { return pixel_format_; }
  uint32_t getNumSamples() const { return num_samples_; }

  // NOTE: cannot resize a texture array after it's been initialized.
  // It is considered immutable after creation.
  // See: https://www.opengl.org/wiki/GLAPI/glTexStorage3D#Description
  // So a resize will result in an entirely new object internally
  // and therefore invalidate anything currently being stored
  void resize(const uint32_t width, const uint32_t height, const uint32_t depth) final;

  void clearPixels() final;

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
  void initResource(const void* pixel_data) override;
  void cleanupResourceBase() final;
  void makeEmpty() final;
  void rebuild(uint32_t width, uint32_t height, uint32_t depth);

  gl::GLuint texture_array_id_;
  gl::GLenum target_;
};

}  // namespace GL
}  // namespace gfx
