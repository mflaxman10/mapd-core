#include "QueryIdMapPixelBuffer.h"
#include <GfxDriver/Enums.h>

using namespace gl;
using ::GfxDriver::PixelFormat;

namespace QueryRenderer {

template <>
void QueryIdMapPixelBuffer<unsigned int>::_init(::GfxDriver::ResourceManager& rsrcMgr,
                                                uint32_t width,
                                                uint32_t height) {
  pbo_ = static_cast<GfxDriver::GL::GLPixelBuffer2d*>(
      rsrcMgr.createPixelBuffer("ID1A/B PBO", width, height, PixelFormat::kR32UI));
}

template <>
void QueryIdMapPixelBuffer<uint32_t>::readIdBuffer(uint32_t width,
                                                   uint32_t height,
                                                   uint32_t* idBuffer) {
  CHECK(pbo_);
  pbo_->readPixels(width, height, PixelFormat::kR32UI, idBuffer);
}

template <>
void QueryIdMapPixelBuffer<int32_t>::_init(::GfxDriver::ResourceManager& rsrcMgr,
                                           uint32_t width,
                                           uint32_t height) {
  pbo_ = static_cast<GfxDriver::GL::GLPixelBuffer2d*>(
      rsrcMgr.createPixelBuffer("ID2 PBO", width, height, PixelFormat::kR32I));
}

template <>
void QueryIdMapPixelBuffer<int32_t>::readIdBuffer(uint32_t width,
                                                  uint32_t height,
                                                  int32_t* idBuffer) {
  CHECK(pbo_);
  pbo_->readPixels(width, height, PixelFormat::kR32I, idBuffer);
}

}  // namespace QueryRenderer
