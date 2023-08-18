#include "GfxDriver/Resources/PixelBuffer2d.h"

#include "GfxDriver/RenderError.h"
#include "GfxDriver/Resources/Buffer.h"

namespace gfx {

PixelBuffer2d::PixelBuffer2d(std::string_view resource_tracking_string,
                             BufferAllocatorShPtr buffer_allocator,
                             uint32_t width,
                             uint32_t height,
                             const PixelFormat pixel_format,
                             void* data)
    : BufferWrapper(resource_tracking_string,
                    std::move(buffer_allocator),
                    {BufferType::kPixelBuffer,
                     0,
                     BufferUsageBits::kNone,
                     BufferAccessType::kHostVisibleCached},
                    std::nullopt)
    , width_(width)
    , height_(height)
    , pixel_format_(pixel_format) {
  RUNTIME_EX_ASSERT(
      width > 0 && height > 0,
      "Invalid dimensions for the 2d pixel buffer:" + std::to_string(width) + "x" +
          std::to_string(height) + ". Dimensions must be > 0");
  BufferWrapper::rebuild(data, width * height * pixelFormatDataSize(pixel_format_));
}

void PixelBuffer2d::resize(uint32_t width, uint32_t height, void* data) {
  if (width != width_ || height != height_) {
    RUNTIME_EX_ASSERT(width > 0 && height > 0,
                      "Invalid dimensions " + std::to_string(width) + "x" +
                          std::to_string(height) +
                          " for the texture. Dimensions must be > 0");

    BufferWrapper::rebuild(data, width * height * pixelFormatDataSize(pixel_format_));

    width_ = width;
    height_ = height;
  }
}

}  // namespace gfx
