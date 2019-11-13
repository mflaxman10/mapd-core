#ifndef GFXDRIVER_GL_RESOURCES_GLBASEBUFFER_H_
#define GFXDRIVER_GL_RESOURCES_GLBASEBUFFER_H_

#include "GLResource.h"
#include "Types.h"

#include <GfxDriver/Resources/Buffer.h>

namespace GfxDriver {
namespace GL {

class GLBaseBuffer : public Buffer {
 public:
  explicit GLBaseBuffer(const DeviceContext& deviceCtx,
                        ResourceType rsrcType,
                        BufferType bufferType,
                        gl::GLenum target = gl::GL_ARRAY_BUFFER,
                        gl::GLenum binding = gl::GL_ARRAY_BUFFER_BINDING,
                        BufferAccessType accessType = BufferAccessType::kHostVisible,
                        BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);
  ~GLBaseBuffer() override;

  virtual uint64_t getNumBytes() const override { return _numBytes; }

  virtual void create(const void* data, uint64_t numBytes) override;
  virtual void rebuild(const void* data, uint64_t numBytes) override;

  // Dynamic buffers only
  virtual void updateSubData(const void* data,
                             uint64_t numBytes,
                             uint64_t byteOffset) override;

 protected:
  void initResource();

  void cleanupResourceBase() override;
  void makeEmpty() override;

  gl::GLenum _target;
  gl::GLenum _binding;
  gl::GLbitfield _usage;

  uint64_t _numBytes;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLBASEBUFFER_H_
