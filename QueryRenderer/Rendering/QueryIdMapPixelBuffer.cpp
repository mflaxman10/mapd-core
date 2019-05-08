#include "QueryIdMapPixelBuffer.h"
#include <GfxDriver/Drivers/GL/GLResourceManager.h>
#include <GfxDriver/Enums.h>

using namespace gl;
using ::GfxDriver::PixelFormat;

namespace QueryRenderer {

template <>
void QueryIdMapPixelBuffer<unsigned int>::_init(
    ::GfxDriver::GL::GLResourceManager& rsrcMgr,
    uint32_t width,
    uint32_t height) {
  _pbo = rsrcMgr.createReadPixelBuffer2d(width, height, PixelFormat::R32UI);
}

template <>
void QueryIdMapPixelBuffer<uint32_t>::readIdBuffer(uint32_t width,
                                                   uint32_t height,
                                                   uint32_t* idBuffer) {
  CHECK(_pbo);

  _pbo->readPixels(width, height, PixelFormat::R32UI, idBuffer);
}

template <>
void QueryIdMapPixelBuffer<int32_t>::_init(::GfxDriver::GL::GLResourceManager& rsrcMgr,
                                           uint32_t width,
                                           uint32_t height) {
  _pbo = rsrcMgr.createReadPixelBuffer2d(width, height, PixelFormat::R32I);
}

template <>
void QueryIdMapPixelBuffer<int32_t>::readIdBuffer(uint32_t width,
                                                  uint32_t height,
                                                  int32_t* idBuffer) {
  CHECK(_pbo);

  _pbo->readPixels(width, height, PixelFormat::R32I, idBuffer);
}

}  // namespace QueryRenderer
