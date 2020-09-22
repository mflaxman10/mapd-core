#pragma once

#include <boost/noncopyable.hpp>

#include "GfxDriver/Resources/BufferWrapperInternalsAccessor.h"
#include "GfxInterop/InteropMappedBufferDescriptor.h"

namespace gfx {

using BufferAccessFlags = std::pair<BufferAccessType, BufferAccessFreq>;

class InteropMapper : boost::noncopyable, public BufferWrapperInternalsAccessor {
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
  const DeviceContext& getDeviceContext() const;

 private:
  virtual InteropMappedBufferDescriptor mapImpl() = 0;
  virtual void unmapImpl() noexcept = 0;
};

}  // namespace gfx
