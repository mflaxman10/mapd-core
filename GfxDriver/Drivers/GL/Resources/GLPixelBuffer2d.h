#pragma once

#include "GfxDriver/Resources/BufferWrapper.h"
#include "GfxDriver/Resources/Enums.h"

namespace GfxDriver {
namespace GL {

/*
  PixelBuffers are only used to read back pixels from the gpu (pixel pack buffer).
  Ultimately this class will be subsumed by a more general purpose StagingBuffer
  class, with PBOs being the OpenGL implementation for asynchronous pixel data
  transfer. For now we'll keep things as simple as possible for our current usage.
*/
class GLPixelBuffer2d : public BufferWrapper {
 public:
  explicit GLPixelBuffer2d(resource_ptr<Buffer> buffer,
                           uint32_t width,
                           uint32_t height,
                           const PixelFormat pixel_format,
                           void* data = nullptr);

  ~GLPixelBuffer2d() override;

  uint32_t getWidth() const { return width_; }
  uint32_t getHeight() const { return height_; }
  PixelFormat getPixelFormat() const { return pixel_format_; }

  void resize(uint32_t width, uint32_t height, void* data = nullptr);

  void readPixels(uint32_t width,
                  uint32_t height,
                  const PixelFormat pixel_format,
                  void* data);

 private:
  void makeEmpty() final;

  uint32_t width_;
  uint32_t height_;
  PixelFormat pixel_format_;
};

}  // namespace GL
}  // namespace GfxDriver
