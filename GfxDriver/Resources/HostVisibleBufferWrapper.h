#pragma once

#include <boost/noncopyable.hpp>

#include "GfxDriver/Resources/BufferWrapper.h"

namespace gfx {

class HostVisibleBufferWrapper : boost::noncopyable {
 public:
  explicit HostVisibleBufferWrapper(resource_ptr<BufferWrapper> source_buffer_wrapper);
  HostVisibleBufferWrapper() = delete;
  virtual ~HostVisibleBufferWrapper() = default;

  inline bool isMapped() const { return is_mapped_; }

  // Discarding the returned BufferWrapper would be a resource leak
  [[nodiscard]] resource_ptr<BufferWrapper>&& releaseSourceBuffer();
  const BufferWrapper& getSourceBufferWrapper() const;

  virtual void map(void** data) = 0;
  virtual void unmap() = 0;

 protected:
  resource_ptr<BufferWrapper> source_buffer_wrapper_;
  bool is_mapped_;

  Buffer& getSourceBuffer();

  friend class ResourceManager;
};

}  // namespace gfx
