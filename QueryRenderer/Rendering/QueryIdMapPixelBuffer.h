#ifndef QUERYRENDERER_QUERYIDMAPPIXELBUFFER_H_
#define QUERYRENDERER_QUERYIDMAPPIXELBUFFER_H_

#include <GfxDriver/Drivers/GL/Resources/GLPixelBuffer2d.h>
#include <GfxDriver/Drivers/GL/Types.h>
#include <GfxDriver/Resources/ResourceManager.h>

#include <memory>

namespace QueryRenderer {

template <typename T>
class QueryIdMapPixelBuffer {
 public:
  QueryIdMapPixelBuffer(::GfxDriver::ResourceManager& rsrcMgr,
                        uint32_t width,
                        uint32_t height)
      : pbo_(nullptr), resource_manager_(rsrcMgr) {
    _init(rsrcMgr, width, height);
  }

  ~QueryIdMapPixelBuffer() { resource_manager_.destroyPixelBuffer(pbo_); }

  uint32_t getWidth() const {
    if (pbo_) {
      return pbo_->getWidth();
    }
    return 0;
  }

  uint32_t getHeight() const {
    if (pbo_) {
      return pbo_->getHeight();
    }
    return 0;
  }

  void resize(uint32_t width, uint32_t height) {
    CHECK(pbo_);
    pbo_->resize(width, height);
  }

  void readIdBuffer(uint32_t width, uint32_t height, T* idBuffer);

  GfxDriver::GL::GLPixelBuffer2d* getPixelBuffer2d() const { return pbo_; }

 private:
  void _init(::GfxDriver::ResourceManager& rsrcMgr, uint32_t width, uint32_t height);

  GfxDriver::GL::GLPixelBuffer2d* pbo_ = nullptr;
  GfxDriver::ResourceManager& resource_manager_;
};

template <>
void QueryIdMapPixelBuffer<uint32_t>::_init(::GfxDriver::ResourceManager& rsrcMgr,
                                            uint32_t width,
                                            uint32_t height);

template <>
void QueryIdMapPixelBuffer<uint32_t>::readIdBuffer(uint32_t width,
                                                   uint32_t height,
                                                   uint32_t* idBuffer);

template <>
void QueryIdMapPixelBuffer<int32_t>::_init(::GfxDriver::ResourceManager& rsrcMgr,
                                           uint32_t width,
                                           uint32_t height);

template <>
void QueryIdMapPixelBuffer<int32_t>::readIdBuffer(uint32_t width,
                                                  uint32_t height,
                                                  int32_t* idBuffer);

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYIDMAPPIXELBUFFER_H_
