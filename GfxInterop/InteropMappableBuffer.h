#pragma once

#include <boost/noncopyable.hpp>

#include "GfxDriver/Resources/BufferWrapper.h"
#include "GfxDriver/Resources/ResourcePtr.h"
#include "GfxInterop/InteropMapper/InteropMapper.h"

namespace gfx {

class InteropMappableBuffer : boost::noncopyable {
 public:
  InteropMappableBuffer() = default;

  BufferWrapper& getSourceBuffer() {
    CHECK(source_buffer_);
    return *source_buffer_;
  }

  const BufferWrapper& getSourceBuffer() const {
    CHECK(source_buffer_);
    return *source_buffer_;
  }

 private:
  resource_ptr<BufferWrapper> source_buffer_;
  std::unique_ptr<InteropMapper> interop_mapper_;
  friend struct InteropBufferFactory;
};

}  // namespace gfx
