#pragma once

#include <boost/noncopyable.hpp>

#include "GfxInterop/InteropMappedBufferDescriptor.h"
#include "GfxInterop/InteropMapper/InteropMapper.h"

namespace gfx {

class InteropMappedBuffer : boost::noncopyable {
 public:
  InteropMappedBuffer() = default;

  InteropMappedBufferDescriptor descriptor;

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
