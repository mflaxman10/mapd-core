#include "QueryIdMapPixelBuffer.h"
#include <Rendering/Renderer/GL/GLResourceManager.h>

using namespace gl;

namespace QueryRenderer {

template <>
void QueryIdMapPixelBuffer<unsigned int>::_init(
    ::Rendering::GL::GLResourceManager* rsrcMgr,
    uint32_t width,
    uint32_t height) {
  _pbo = rsrcMgr->createReadPixelBuffer2d(width, height, GL_RED_INTEGER, GL_UNSIGNED_INT);
}

template <>
void QueryIdMapPixelBuffer<uint32_t>::readIdBuffer(uint32_t width,
                                                   uint32_t height,
                                                   uint32_t* idBuffer) {
  CHECK(_pbo);

  _pbo->readPixels(width, height, GL_UNSIGNED_INT, idBuffer);
}

template <>
void QueryIdMapPixelBuffer<int32_t>::_init(::Rendering::GL::GLResourceManager* rsrcMgr,
                                           uint32_t width,
                                           uint32_t height) {
  _pbo = rsrcMgr->createReadPixelBuffer2d(width, height, GL_RED_INTEGER, GL_INT);
}

template <>
void QueryIdMapPixelBuffer<int32_t>::readIdBuffer(uint32_t width,
                                                  uint32_t height,
                                                  int32_t* idBuffer) {
  CHECK(_pbo);

  _pbo->readPixels(width, height, GL_INT, idBuffer);
}

}  // namespace QueryRenderer
