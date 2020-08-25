#include "GfxDriver/Drivers/GL/Resources/GLHostVisibleBufferWrapper.h"

#include <glbinding/gl/bitfield.h>
#include <glbinding/gl/functions.h>

#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/Resources/GLBaseBuffer.h"

namespace gfx {
namespace GL {

namespace {

gl::BufferAccessMask build_access_mask_for_mapping(gl::GLbitfield buffer_usage) {
  using gl::BufferAccessMask;
  using gl::BufferStorageMask;
  using gl::GLbitfield;
  GLbitfield map_flags = static_cast<GLbitfield>(BufferAccessMask::GL_NONE_BIT);
  if (buffer_usage & static_cast<GLbitfield>(gl::BufferStorageMask::GL_MAP_READ_BIT)) {
    map_flags |= static_cast<GLbitfield>(BufferAccessMask::GL_MAP_READ_BIT);
  }
  if (buffer_usage & static_cast<GLbitfield>(gl::BufferStorageMask::GL_MAP_WRITE_BIT)) {
    map_flags |= static_cast<GLbitfield>(BufferAccessMask::GL_MAP_WRITE_BIT);
  }
  if (buffer_usage &
      static_cast<GLbitfield>(gl::BufferStorageMask::GL_MAP_PERSISTENT_BIT)) {
    map_flags |= static_cast<GLbitfield>(BufferAccessMask::GL_MAP_PERSISTENT_BIT);
  }
  if (buffer_usage &
      static_cast<GLbitfield>(gl::BufferStorageMask::GL_MAP_COHERENT_BIT)) {
    map_flags |= static_cast<GLbitfield>(BufferAccessMask::GL_MAP_COHERENT_BIT);
  }

  return static_cast<BufferAccessMask>(map_flags);
}

}  // namespace

GLHostVisibleBufferWrapper::GLHostVisibleBufferWrapper(
    resource_ptr<BufferWrapper> source_buffer_wrapper)
    : HostVisibleBufferWrapper(std::move(source_buffer_wrapper)) {}

GLHostVisibleBufferWrapper::~GLHostVisibleBufferWrapper() {
  if (is_mapped_) {
    unmap();
  }
}

void GLHostVisibleBufferWrapper::map(void** data) {
  CHECK(!is_mapped_);
  CHECK(source_buffer_wrapper_);
  CHECK(data);

  auto& gl_buffer = static_cast<GLBaseBuffer&>(getSourceBuffer());
  (*data) = CHECK_GL_ERROR(
      gl::glMapNamedBufferRange(static_cast<gl::GLuint>(gl_buffer.getResourceHandle()),
                                0,
                                gl_buffer.getNumBytes(),
                                build_access_mask_for_mapping(gl_buffer.usage_)));
  CHECK(*data);
  is_mapped_ = true;

  gl::GLint min_map_buffer_alignment{0};
  try {
    CHECK_GL_ERROR(
        gl::glGetIntegerv(gl::GL_MIN_MAP_BUFFER_ALIGNMENT, &min_map_buffer_alignment));
  } catch (...) {
    unmap();
    std::rethrow_exception(std::current_exception());
  }

  CHECK_EQ(gl_buffer.getNumBytes() % min_map_buffer_alignment, uint64_t(0))
      << gl_buffer.getNumBytes() << " " << min_map_buffer_alignment;
}

void GLHostVisibleBufferWrapper::unmap() {
  // TODO(croot): should we do a sync here?
  CHECK(is_mapped_);
  CHECK_GL_ERROR(gl::glUnmapNamedBuffer(
      static_cast<gl::GLuint>(getSourceBuffer().getResourceHandle())));
  is_mapped_ = false;
}

}  // namespace GL
}  // namespace gfx
