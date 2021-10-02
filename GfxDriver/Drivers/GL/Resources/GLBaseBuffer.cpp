#include "GfxDriver/Drivers/GL/Resources/GLBaseBuffer.h"

#include <glbinding/gl/bitfield.h>
#include <glbinding/gl/functions.h>
#include <unordered_map>

#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"

namespace gfx {
namespace GL {

namespace {

gl::GLenum target_from_buffer_type(const BufferType type) {
  switch (type) {
    case BufferType::kVertexBuffer:
      return gl::GL_ARRAY_BUFFER;
    case BufferType::kPixelBuffer:
      return gl::GL_PIXEL_PACK_BUFFER;
    case BufferType::kUniformBuffer:
      return gl::GL_UNIFORM_BUFFER;
    case BufferType::kIndexBuffer:
      return gl::GL_ELEMENT_ARRAY_BUFFER;
    case BufferType::kIndirectDrawVertexBuffer:
    case BufferType::kIndirectDrawIndexBuffer:
      return gl::GL_DRAW_INDIRECT_BUFFER;
    case BufferType::kShaderStorageBuffer:
      return gl::GL_SHADER_STORAGE_BUFFER;
    case BufferType::kUnspecified:
    case BufferType::kCOUNT:
      UNREACHABLE() << type;
  }
  return gl::GL_NONE;
}

gl::GLenum binding_from_buffer_type(const BufferType type) {
  switch (type) {
    case BufferType::kVertexBuffer:
      return gl::GL_ARRAY_BUFFER_BINDING;
    case BufferType::kPixelBuffer:
      return gl::GL_PIXEL_PACK_BUFFER_BINDING;
    case BufferType::kUniformBuffer:
      return gl::GL_UNIFORM_BUFFER_BINDING;
    case BufferType::kIndexBuffer:
      return gl::GL_ELEMENT_ARRAY_BUFFER_BINDING;
    case BufferType::kIndirectDrawVertexBuffer:
    case BufferType::kIndirectDrawIndexBuffer:
      return gl::GL_DRAW_INDIRECT_BUFFER_BINDING;
    case BufferType::kShaderStorageBuffer:
      return gl::GL_SHADER_STORAGE_BUFFER_BINDING;
    case BufferType::kUnspecified:
    case BufferType::kCOUNT:
      UNREACHABLE() << type;
  }
  return gl::GL_NONE;
}

}  // namespace

GLBaseBuffer::GLBaseBuffer(const DeviceContext& device_ctx,
                           std::string_view resource_tracking_string,
                           const BufferCreateInfo& create_info)
    : Buffer(device_ctx, resource_tracking_string, create_info)
    , usage_(buildBufferStorageMask(create_info.access_type, create_info.access_freq)) {
  initResource();
  if (create_info.size > 0) {
    create(nullptr, create_info.size);
  }
}

GLBaseBuffer::~GLBaseBuffer() {
  cleanupResource();
}

void GLBaseBuffer::initResource() {
  if (!resource_handle_) {
    gl::GLuint gl_resource_handle = 0;
    CHECK_GL_ERROR(gl::glCreateBuffers(1, &gl_resource_handle));
    resource_handle_ = gl_resource_handle;
  }
}

void GLBaseBuffer::cleanupResourceBase() {
  if (resource_handle_) {
    gl::GLuint gl_resource_handle = resource_handle_;
    CHECK_GL_ERROR(gl::glDeleteBuffers(1, &gl_resource_handle));
  }

  makeEmpty();
}

void GLBaseBuffer::makeEmpty() {
  resource_handle_ = 0;
  setSize(0ull);
}

uint64_t GLBaseBuffer::getGpuAllocationSize() const {
  // This is the minimum. Alignment and other requirements may grow it in the driver
  return getNumBytes();
}

void GLBaseBuffer::rebuild(const void* data, uint64_t num_bytes) {
  gl::GLint bound_buffer;
  CHECK_GL_ERROR(gl::glGetIntegerv(binding_from_buffer_type(getType()), &bound_buffer));
  const bool bind = (static_cast<gl::GLuint>(bound_buffer) == resource_handle_);
  cleanupResourceBase();
  initResource();
  create(data, num_bytes);
  if (bind) {
    CHECK_GL_ERROR(
        gl::glBindBuffer(target_from_buffer_type(getType()), resource_handle_));
  }
}

void GLBaseBuffer::create(const void* data, uint64_t num_bytes) {
  if (getNumBytes() != 0) {
    THROW_RUNTIME_EX(
        "Attempting to create an already allocated GLBuffer, use rebuild() instead.");
  }

  CHECK(num_bytes > 0ULL);

  // Since we don't map buffers or use client storage, the only usage that matters for
  // OpenGL is GL_DYNAMIC_DRAW, which allows using glBufferSubData to update buffer
  // content, requiring GL_DYNAMIC_STORAGE_BIT. We can always copy to/from non-dynamic
  // storage buffers. In Vulkan we'll also need to manage staging buffers which will
  // require host visible (mappable) buffers that the host can modify and then transfer to
  // device local buffers. The enums and flags fed to basebuffer will likely change in the
  // future to better account for the Vulkan use case, but keeping the _DRAW vs _COPY
  // semantic preserves the current use delineation (we can spot device only buffers
  // still).
  CHECK_GL_ERROR(gl::glNamedBufferStorage(
      resource_handle_, num_bytes, data, static_cast<gl::BufferStorageMask>(usage_)));
  CHECK_GL_MEMORY_ERROR();

  setSize(num_bytes);

  setUsable();
}

void GLBaseBuffer::updateSubData(const void* data,
                                 uint64_t num_bytes,
                                 uint64_t byte_offset) {
  RUNTIME_EX_ASSERT(byte_offset + num_bytes <= getNumBytes(),
                    "Cannot update GL buffer with " + std::to_string(num_bytes) +
                        " bytes starting at byteOffset: " + std::to_string(byte_offset) +
                        " as it would overrun the buffer of " +
                        std::to_string(getNumBytes()) + " bytes.");
  RUNTIME_EX_ASSERT(
      usage_ & static_cast<gl::GLbitfield>(gl::BufferStorageMask::GL_DYNAMIC_STORAGE_BIT),
      "Cannot update a non-dynamic GL buffer.");
  CHECK_GL_ERROR(
      gl::glNamedBufferSubData(resource_handle_, byte_offset, num_bytes, data));
}

void GLBaseBuffer::getData(void* data, const uint64_t num_bytes) {
  RUNTIME_EX_ASSERT(num_bytes <= getNumBytes(),
                    "Cannot get data from GL buffer, requested number of bytes " +
                        std::to_string(num_bytes) + " is greater than the buffer size " +
                        std::to_string(getNumBytes()));
  CHECK_GL_ERROR(gl::glGetNamedBufferSubData(resource_handle_, 0, num_bytes, data));
}

}  // namespace GL
}  // namespace gfx
