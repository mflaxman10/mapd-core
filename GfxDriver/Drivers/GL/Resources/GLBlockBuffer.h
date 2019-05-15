#ifndef GFXDRIVER_GL_RESOURCES_GLBLOCKBUFFER_H_
#define GFXDRIVER_GL_RESOURCES_GLBLOCKBUFFER_H_

#include "../TypeGL.h"
#include "GLLayoutBuffer.h"
#include "GLShaderBlockLayout.h"
#include "Types.h"

namespace GfxDriver {
namespace GL {

class GLBlockBuffer : public GLLayoutBuffer<GLShaderBlockLayout> {
 public:
  explicit GLBlockBuffer(const DeviceContext& deviceCtx,
                         GLResourceType rsrcType,
                         GLBufferType type,
                         gl::GLenum target,
                         gl::GLenum binding,
                         BufferAccessType accessType = BufferAccessType::kHostVisible,
                         BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic);

  explicit GLBlockBuffer(const DeviceContext& deviceCtx,
                         GLResourceType rsrcType,
                         GLBufferType type,
                         gl::GLenum target,
                         gl::GLenum binding,
                         uint64_t numBytes,
                         BufferAccessType accessType = BufferAccessType::kHostVisible,
                         BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic);
  ~GLBlockBuffer() override;

  uint64_t getNumBytesInBlock(const GLShaderBlockLayoutShPtr& layoutPtr = nullptr) const;
  uint64_t getNumBytesPerItem(const GLShaderBlockLayoutShPtr& layoutPtr = nullptr) const;
  uint64_t getNumAlignmentBytes() const;

  void create(void* data,
              const uint64_t numBytes,
              const GLShaderBlockLayoutShPtr& layoutPtr = nullptr) final;

 protected:
  void _makeEmpty() final;

  void _validateBufferLayout(uint64_t numBytes,
                             uint64_t offsetBytes,
                             const GLBufferLayoutShPtr& layoutPtr,
                             bool replaceExistingLayout = false,
                             const std::string& errPrefix = "") final;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLBLOCKBUFFER_H_
