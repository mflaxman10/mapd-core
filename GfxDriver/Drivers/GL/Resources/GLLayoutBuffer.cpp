#include "GfxDriver/Drivers/GL/Resources/GLLayoutBuffer.h"

namespace GfxDriver {
namespace GL {

void GLLayoutBuffer::makeEmpty() {
  GLBaseBuffer::makeEmpty();
  getLayoutManager().deleteAllBufferLayouts();
}

void GLLayoutBuffer::create(const void* data,
                            const uint64_t num_bytes,
                            const BufferLayoutShPtr& layout) {
  GLBaseBuffer::create(data, num_bytes);
  if (layout) {
    // this only happens with (you guessed it) Legacy Symbol
    getLayoutManager().deleteBufferLayoutsExcept(layout);
    getLayoutManager().updateBufferLayouts(layout, num_bytes, 0);
  } else {
    getLayoutManager().deleteAllBufferLayouts();
  }
}

void GLLayoutBuffer::updateSubData(const void* data,
                                   const uint64_t num_bytes,
                                   const uint64_t offset_bytes,
                                   const BufferLayoutShPtr& layout) {
  CHECK(layout.get());
  getLayoutManager().validateBufferLayout(num_bytes, offset_bytes, layout);
  GLBaseBuffer::updateSubData(data, num_bytes, offset_bytes);
  getLayoutManager().updateBufferLayouts(layout, num_bytes, offset_bytes);
}

}  // namespace GL
}  // namespace GfxDriver
