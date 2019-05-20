#ifndef GFXDRIVER_GL_RESOURCES_GLBASEBUFFER_H_
#define GFXDRIVER_GL_RESOURCES_GLBASEBUFFER_H_

#include "GLResource.h"
#include "Types.h"

namespace GfxDriver {
namespace GL {

class GLBaseBuffer : public Resource {
 public:
  explicit GLBaseBuffer(const DeviceContext& deviceCtx,
                        ResourceType rsrcType,
                        GLBufferType bufferType,
                        gl::GLenum target = gl::GL_ARRAY_BUFFER,
                        gl::GLenum binding = gl::GL_ARRAY_BUFFER_BINDING,
                        BufferAccessType accessType = BufferAccessType::kHostVisible,
                        BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);
  ~GLBaseBuffer() override;

  ResourceHandle getResourceHandle() const final { return _bufferId; }
  GLBufferType getType() const { return _type; }

  uint64_t getNumBytes() const { return _numBytes; }

  virtual void create(const void* data, uint64_t numBytes);
  virtual void rebuild(const void* data, uint64_t numBytes);

  // Dynamic buffers only
  virtual void updateSubData(const void* data, uint64_t numBytes, uint64_t byteOffset);

 protected:
  void _initResource();

  void _cleanupResource() override;
  void _makeEmpty() override;

  GLBufferType _type;
  gl::GLuint _bufferId;
  gl::GLenum _target;
  gl::GLenum _binding;
  gl::GLbitfield _usage;

  uint64_t _numBytes;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLBASEBUFFER_H_
