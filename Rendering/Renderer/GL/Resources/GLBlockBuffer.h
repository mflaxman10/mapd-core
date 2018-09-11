#ifndef RENDERING_GL_RESOURCES_GLBLOCKBUFFER_H_
#define RENDERING_GL_RESOURCES_GLBLOCKBUFFER_H_

#include "../TypeGL.h"
#include "GLLayoutBuffer.h"
#include "GLShaderBlockLayout.h"
#include "Types.h"

namespace Rendering {
namespace GL {
namespace Resources {

class GLBlockBuffer : public GLLayoutBuffer<GLShaderBlockLayout> {
 public:
  virtual ~GLBlockBuffer();

  uint64_t getNumBytesInBlock(const GLShaderBlockLayoutShPtr& layoutPtr = nullptr) const;
  uint64_t getNumBytesPerItem(const GLShaderBlockLayoutShPtr& layoutPtr = nullptr) const;
  uint64_t getNumAlignmentBytes() const;

  void create(void* data,
              const uint64_t numBytes,
              const GLShaderBlockLayoutShPtr& layoutPtr = nullptr) final;

  template <typename T>
  void setAttrData(uint32_t idx, const std::string& attrName, T attrValue) {
    _updateSubData(attrName, &attrValue, sizeof(T), 1, idx);
  }

  template <typename T>
  void setAttrData(uint32_t idx,
                   const std::string& attrName,
                   const std::vector<T>& attrValue) {
    _updateSubData(attrName, &attrValue[0], sizeof(T), attrValue.size(), idx);
  }

  template <typename T, uint32_t N>
  void setAttrData(uint32_t idx,
                   const std::string& attrName,
                   const std::array<T, N>& attrValue) {
    _updateSubData(attrName, &attrValue[0], static_cast<uint64_t>(sizeof(T)), N, idx);
  }

 protected:
  explicit GLBlockBuffer(const RendererWkPtr& rendererPtr,
                         GLResourceType rsrcType,
                         GLBufferType type,
                         gl::GLenum target,
                         gl::GLenum binding,
                         BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
                         BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC);

  explicit GLBlockBuffer(const RendererWkPtr& rendererPtr,
                         GLResourceType rsrcType,
                         GLBufferType type,
                         gl::GLenum target,
                         gl::GLenum binding,
                         uint64_t numBytes,
                         BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
                         BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC);

  void _makeEmpty() final;

  void _validateBufferLayout(uint64_t numBytes,
                             uint64_t offsetBytes,
                             const GLBufferLayoutShPtr& layoutPtr,
                             bool replaceExistingLayout = false,
                             const std::string& errPrefix = "") final;

  void _updateSubData(const std::string& attrName,
                      const void* data,
                      uint64_t bytesPerComponent,
                      uint64_t numComponents,
                      int idx);
};

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_RESOURCES_GLBLOCKBUFFER_H_
