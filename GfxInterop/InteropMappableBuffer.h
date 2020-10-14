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
    CHECK(interop_mapper_);
    return interop_mapper_->getSourceBuffer();
  }

  const BufferWrapper& getSourceBuffer() const {
    CHECK(interop_mapper_);
    // grab a const ref to force a const InteropMapper::getSourceBuffer() call.
    // This isn't necessarily needed, but it makes this more explicit (it would call the
    // non-const version otherwise, perhaps by surprise).
    auto const& interop_mapper_ref = *interop_mapper_;
    return interop_mapper_ref.getSourceBuffer();
  }

 private:
  std::unique_ptr<InteropMapper> interop_mapper_;

  friend struct InteropBufferFactory;
};

}  // namespace gfx
