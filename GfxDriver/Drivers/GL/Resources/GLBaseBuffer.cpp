#include "GLBaseBuffer.h"
#include <glbinding/gl/bitfield.h>
#include <glbinding/gl/functions.h>
#include <unordered_map>
#include "../MapDGL.h"
#include "../OpenGLContext.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

GLBaseBuffer::GLBaseBuffer(const DeviceContextWkPtr& deviceCtxPtr,
                           GLResourceType rsrcType,
                           GLBufferType type,
                           GLenum target,
                           GLenum binding,
                           BufferAccessType accessType,
                           BufferAccessFreq accessFreq)
    : GLResource(deviceCtxPtr, rsrcType)
    , _type(type)
    , _bufferId(0)
    , _target(target)
    , _binding(binding)
    , _usage(buildBufferStorageMask(accessType, accessFreq))
    , _numBytes(0) {
  _initResource();
}

GLBaseBuffer::~GLBaseBuffer() {
  cleanupResource();
}

void GLBaseBuffer::_initResource() {
  validateDevice_maybe_deprecate(__FILE__, __LINE__);

  if (!_bufferId) {
    MAPD_CHECK_GL_ERROR(glCreateBuffers(1, &_bufferId));
  }
}

void GLBaseBuffer::_cleanupResource() {
  if (_bufferId) {
    MAPD_CHECK_GL_ERROR(glDeleteBuffers(1, &_bufferId));
    _bufferId = 0;
  }

  _makeEmpty();
}

void GLBaseBuffer::_makeEmpty() {
  _bufferId = 0;
  _numBytes = 0;
}

void GLBaseBuffer::rebuild(const void* data, uint64_t numBytes) {
  GLint bound_buffer;
  MAPD_CHECK_GL_ERROR(glGetIntegerv(_binding, &bound_buffer));
  const bool bind = (static_cast<GLuint>(bound_buffer) == _bufferId);
  _cleanupResource();
  _initResource();
  create(data, numBytes);
  if (bind) {
    MAPD_CHECK_GL_ERROR(glBindBuffer(_target, _bufferId));
  }
}

void GLBaseBuffer::create(const void* data, uint64_t numBytes) {
  validateDevice_maybe_deprecate(__FILE__, __LINE__);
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
      _bufferId, numBytes, data, static_cast<BufferStorageMask>(_usage)));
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

  validateDevice_maybe_deprecate(__FILE__, __LINE__);

  RUNTIME_EX_ASSERT(
      _usage & static_cast<GLbitfield>(BufferStorageMask::GL_DYNAMIC_STORAGE_BIT),
      "Cannot update a non-dynamic GL buffer.");
  MAPD_CHECK_GL_ERROR(glNamedBufferSubData(_bufferId, byteOffset, numBytes, data));
}

}  // namespace GL
}  // namespace GfxDriver
