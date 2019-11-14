#ifndef GFXDRIVER_GL_RESOURCES_GLBLOCKBUFFER_H_
#define GFXDRIVER_GL_RESOURCES_GLBLOCKBUFFER_H_

#include "GLLayoutBuffer.h"
#include "GfxDriver/Resources/ShaderBlockLayout.h"
#include "GfxDriver/TypeGLSL.h"
#include "Types.h"

namespace GfxDriver {
namespace GL {

class GLBlockBuffer : public GLLayoutBuffer<ShaderBlockLayout> {
 public:
  explicit GLBlockBuffer(const DeviceContext& deviceCtx,
                         ResourceType rsrcType,
                         BufferType type,
                         gl::GLenum target,
                         gl::GLenum binding,
                         BufferAccessType accessType = BufferAccessType::kHostVisible,
                         BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic);

  explicit GLBlockBuffer(const DeviceContext& deviceCtx,
                         ResourceType rsrcType,
                         BufferType type,
                         gl::GLenum target,
                         gl::GLenum binding,
                         uint64_t numBytes,
                         BufferAccessType accessType = BufferAccessType::kHostVisible,
                         BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic);
  ~GLBlockBuffer() override;

  uint64_t getNumBytesInBlock(const ShaderBlockLayoutShPtr& layoutPtr = nullptr) const;
  uint64_t getNumBytesPerItem(const ShaderBlockLayoutShPtr& layoutPtr = nullptr) const;

  void create(void* data,
              const uint64_t numBytes,
              const ShaderBlockLayoutShPtr& layoutPtr = nullptr) final;

 protected:
  void makeEmpty() final;

  void _validateBufferLayout(uint64_t numBytes,
                             uint64_t offsetBytes,
                             const BufferLayoutShPtr& layoutPtr,
                             bool replaceExistingLayout = false,
                             const std::string& errPrefix = "") final;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLBLOCKBUFFER_H_
