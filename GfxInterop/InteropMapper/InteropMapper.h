#pragma once

#include <boost/noncopyable.hpp>

#include "GfxDriver/Resources/BufferWrapperInternalsAccessor.h"
#include "GfxInterop/InteropMappedBufferDescriptor.h"

namespace gfx {

using BufferAccessFlags = std::pair<BufferAccessType, BufferAccessFreq>;

class InteropMapper : boost::noncopyable, public BufferWrapperInternalsAccessor {
 public:
  InteropMapper(resource_ptr<BufferWrapper>&& source_buffer);
  virtual ~InteropMapper() = default;

  BufferWrapper& getSourceBuffer();
  virtual const BufferWrapper& getSourceBuffer() const;

  bool isMapped() const { return is_mapped_; }

  InteropMappedBufferDescriptor map();
  void unmap() noexcept;

 protected:
  resource_ptr<BufferWrapper> source_buffer_;
  bool is_mapped_;

  DeviceId getDeviceId() const;
  const DeviceContext& getDeviceContext() const;

 private:
  virtual InteropMappedBufferDescriptor mapImpl() = 0;
  virtual void unmapImpl() noexcept = 0;

  friend struct InteropBufferFactory;
};

}  // namespace gfx
