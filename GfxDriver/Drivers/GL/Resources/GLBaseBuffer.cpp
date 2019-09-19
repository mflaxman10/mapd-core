#include "GLBaseBuffer.h"
#include <glbinding/gl/bitfield.h>
#include <glbinding/gl/functions.h>
#include <unordered_map>
#include "../MapDGL.h"
#include "../OpenGLContext.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

GLBaseBuffer::GLBaseBuffer(const DeviceContext& deviceCtx,
                           ResourceType rsrcType,
                           BufferType type,
                           GLenum target,
                           GLenum binding,
                           BufferAccessType accessType,
                           BufferAccessFreq accessFreq)
    : Buffer(deviceCtx, rsrcType, type)
    , _target(target)
    , _binding(binding)
    , _usage(buildBufferStorageMask(accessType, accessFreq))
    , _numBytes(0) {
  initResource();
}

GLBaseBuffer::~GLBaseBuffer() {
  cleanupResource();
}

void GLBaseBuffer::initResource() {
  if (!resource_handle_) {
    MAPD_CHECK_GL_ERROR(glCreateBuffers(1, &resource_handle_));
  }
}

void GLBaseBuffer::cleanupResourceBase() {
  if (resource_handle_) {
    MAPD_CHECK_GL_ERROR(glDeleteBuffers(1, &resource_handle_));
    resource_handle_ = 0;
  }

  makeEmpty();
}

void GLBaseBuffer::makeEmpty() {
  resource_handle_ = 0;
  _numBytes = 0;
}

void GLBaseBuffer::rebuild(const void* data, uint64_t numBytes) {
  GLint bound_buffer;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(_binding, &bound_buffer));
  const bool bind = (static_cast<GLuint>(bound_buffer) == resource_handle_);
  cleanupResourceBase();
  initResource();
  create(data, numBytes);
  if (bind) {
    MAPD_CHECK_GL_ERROR(glBindBuffer(_target, resource_handle_));
  }
}

void GLBaseBuffer::create(const void* data, uint64_t numBytes) {
  if (_numBytes != 0) {
    THROW_RUNTIME_EX(
        "Attempting to create an already allocated GLBuffer, use rebuild() instead.");
  }

  // Since we don't map buffers or use client storage, the only usage that matters for
  // OpenGL is GL_DYNAMIC_DRAW, which allows using glBufferSubData to update buffer
  // content, requiring GL_DYNAMIC_STORAGE_BIT. We can always copy to/from non-dynamic
  // storage buffers. In Vulkan we'll also need to manage staging buffers which will
  // require host visible (mappable) buffers that the host can modify and then transfer to
  // device local buffers. The enums and flags fed to basebuffer will likely change in the
  // future to better account for the Vulkan use case, but keeping the _DRAW vs _COPY
  // semantic preserves the current use delineation (we can spot device only buffers
  // still).
  MAPD_CHECK_GL_ERROR(glNamedBufferStorage(
      resource_handle_, numBytes, data, static_cast<BufferStorageMask>(_usage)));
  MAPD_CHECK_GL_MEMORY_ERROR();

  _numBytes = numBytes;

  setUsable();
}

void GLBaseBuffer::updateSubData(const void* data,
                                 uint64_t numBytes,
                                 uint64_t byteOffset) {
  RUNTIME_EX_ASSERT(byteOffset + numBytes <= _numBytes,
                    "Cannot update GL buffer with " + std::to_string(numBytes) +
                        " bytes starting at byteOffset: " + std::to_string(byteOffset) +
                        " as it would overrun the buffer of " +
                        std::to_string(_numBytes) + " bytes.");
  RUNTIME_EX_ASSERT(
      _usage & static_cast<GLbitfield>(BufferStorageMask::GL_DYNAMIC_STORAGE_BIT),
      "Cannot update a non-dynamic GL buffer.");
  MAPD_CHECK_GL_ERROR(glNamedBufferSubData(resource_handle_, byteOffset, numBytes, data));
}

}  // namespace GL
}  // namespace GfxDriver
