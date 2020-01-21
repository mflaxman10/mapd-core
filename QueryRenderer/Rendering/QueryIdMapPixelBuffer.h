#pragma once

#include <memory>

#include "GfxDriver/Drivers/GL/Resources/GLPixelBuffer2d.h"
#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/Resources/ResourceManager.h"

namespace QueryRenderer {

template <typename T>
class QueryIdMapPixelBuffer {
 public:
  QueryIdMapPixelBuffer(::GfxDriver::ResourceManager& rsrcMgr,
                        uint32_t width,
                        uint32_t height)
      : resource_manager_(rsrcMgr) {
    _init(rsrcMgr, width, height);
  }

  ~QueryIdMapPixelBuffer() { resource_manager_.destroyBuffer(std::move(pbo_)); }

  uint32_t getWidth() const {
    if (pbo_) {
      return getPixelBuffer2d()->getWidth();
    }
    return 0;
  }

  uint32_t getHeight() const {
    if (pbo_) {
      return getPixelBuffer2d()->getHeight();
    }
    return 0;
  }

  void resize(uint32_t width, uint32_t height) {
    CHECK(pbo_);
    getPixelBuffer2d()->resize(width, height);
  }

  void readIdBuffer(uint32_t width, uint32_t height, T* idBuffer);

  inline GfxDriver::GL::GLPixelBuffer2d* getPixelBuffer2d() const {
    return static_cast<GfxDriver::GL::GLPixelBuffer2d*>(pbo_.get());
  }

 private:
  void _init(::GfxDriver::ResourceManager& rsrcMgr, uint32_t width, uint32_t height);

  GfxDriver::resource_ptr<GfxDriver::BufferWrapper> pbo_;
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
