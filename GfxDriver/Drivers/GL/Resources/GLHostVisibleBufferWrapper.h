#pragma once

#include "GfxDriver/Resources/HostVisibleBufferWrapper.h"

namespace gfx {
namespace GL {

class GLHostVisibleBufferWrapper : public HostVisibleBufferWrapper {
 public:
  explicit GLHostVisibleBufferWrapper(resource_ptr<BufferWrapper> source_buffer_wrapper);
  GLHostVisibleBufferWrapper() = delete;
  ~GLHostVisibleBufferWrapper() override;

  void map(void** data) override;
  void unmap() override;
};

}  // namespace GL
}  // namespace gfx
