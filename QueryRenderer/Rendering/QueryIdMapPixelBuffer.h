#ifndef QUERYRENDERER_QUERYIDMAPPIXELBUFFER_H_
#define QUERYRENDERER_QUERYIDMAPPIXELBUFFER_H_

#include <Rendering/Renderer/GL/Resources/GLPixelBuffer2d.h>
#include <Rendering/Renderer/GL/Types.h>

#include <memory>

namespace QueryRenderer {

template <typename T>
class QueryIdMapPixelBuffer {
 public:
  QueryIdMapPixelBuffer(::Rendering::GL::GLResourceManager* rsrcMgr,
                        uint32_t width,
                        uint32_t height)
      : _pbo(nullptr) {
    _init(rsrcMgr, width, height);
  }

  ~QueryIdMapPixelBuffer() {}

  uint32_t getWidth() const {
    if (_pbo) {
      return _pbo->getWidth();
    }
    return 0;
  }

  uint32_t getHeight() const {
    if (_pbo) {
      return _pbo->getHeight();
    }
    return 0;
  }

  void resize(uint32_t width, uint32_t height) {
    CHECK(_pbo);

    _pbo->resize(width, height);
  }

  void readIdBuffer(uint32_t width, uint32_t height, T* idBuffer);

  ::Rendering::GL::Resources::GLPixelBuffer2dShPtr getPixelBuffer2d() const {
    return _pbo;
  }

 private:
  void _init(::Rendering::GL::GLResourceManager* rsrcMgr,
             uint32_t width,
             uint32_t height);

  ::Rendering::GL::Resources::GLPixelBuffer2dShPtr _pbo;
};

template <>
void QueryIdMapPixelBuffer<uint32_t>::_init(::Rendering::GL::GLResourceManager* rsrcMgr,
                                            uint32_t width,
                                            uint32_t height);

template <>
void QueryIdMapPixelBuffer<uint32_t>::readIdBuffer(uint32_t width,
                                                   uint32_t height,
                                                   uint32_t* idBuffer);

template <>
void QueryIdMapPixelBuffer<int32_t>::_init(::Rendering::GL::GLResourceManager* rsrcMgr,
                                           uint32_t width,
                                           uint32_t height);

template <>
void QueryIdMapPixelBuffer<int32_t>::readIdBuffer(uint32_t width,
                                                  uint32_t height,
                                                  int32_t* idBuffer);

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYIDMAPPIXELBUFFER_H_
