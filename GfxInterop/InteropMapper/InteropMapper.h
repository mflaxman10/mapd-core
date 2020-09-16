#pragma once

#include <boost/noncopyable.hpp>

#include "GfxDriver/Resources/BufferWrapper.h"
#include "GfxInterop/InteropMappedBufferDescriptor.h"

namespace gfx {

class InteropMapper : boost::noncopyable {
 public:
  InteropMapper(BufferWrapper& source_buffer);
  virtual ~InteropMapper() = default;

  bool isMapped() const { return is_mapped_; }

  InteropMappedBufferDescriptor map();
  void unmap() noexcept;

 protected:
  BufferWrapper& source_buffer_;
  bool is_mapped_;

  DeviceId getDeviceId() const;

 private:
  virtual InteropMappedBufferDescriptor mapImpl() = 0;
  virtual void unmapImpl() noexcept = 0;
};

}  // namespace gfx
