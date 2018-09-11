#ifndef RENDERING_GL_RESOURCES_GLBASEBUFFER_H_
#define RENDERING_GL_RESOURCES_GLBASEBUFFER_H_

#include "GLResource.h"
#include "Types.h"

namespace Rendering {
namespace GL {
namespace Resources {

class GLBaseBuffer : public GLResource {
 public:
  virtual ~GLBaseBuffer();

  gl::GLuint getId() const final { return _bufferId; }
  GLBufferType getType() const { return _type; }

  uint64_t getNumBytes() const { return _numBytes; }

  virtual void create(const void* data, uint64_t numBytes);
  virtual void rebuild(const void* data, uint64_t numBytes);

  // Dynamic buffers only
  virtual void updateSubData(const void* data, uint64_t numBytes, uint64_t byteOffset);

 protected:
  explicit GLBaseBuffer(const RendererWkPtr& rendererPtr,
                        GLResourceType rsrcType,
                        GLBufferType bufferType,
                        gl::GLenum target = gl::GL_ARRAY_BUFFER,
                        gl::GLenum binding = gl::GL_ARRAY_BUFFER_BINDING,
                        BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
                        BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  void _initResource();

  virtual void _cleanupResource() override;
  virtual void _makeEmpty() override;

  GLBufferType _type;
  gl::GLuint _bufferId;
  gl::GLenum _target;
  gl::GLenum _binding;
  gl::GLbitfield _usage;

  uint64_t _numBytes;
};

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_RESOURCES_GLBASEBUFFER_H_
