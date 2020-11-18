#pragma once

#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/PixelBuffer2d.h"

namespace gfx {
namespace GL {

/*
  PixelBuffers are only used to read back pixels from the gpu (pixel pack buffer).
  Ultimately this class will be subsumed by a more general purpose StagingBuffer
  class, with PBOs being the OpenGL implementation for asynchronous pixel data
  transfer. For now we'll keep things as simple as possible for our current usage.
*/
class GLPixelBuffer2d : public PixelBuffer2d {
 public:
  explicit GLPixelBuffer2d(resource_ptr<Buffer> buffer,
                           uint32_t width,
                           uint32_t height,
                           const PixelFormat pixel_format,
                           void* data = nullptr);
  ~GLPixelBuffer2d() override = default;

  void readPixels(uint32_t width,
                  uint32_t height,
                  const PixelFormat pixel_format,
                  void* data) final;
};

}  // namespace GL
}  // namespace gfx
