#ifndef GFXDRIVER_GL_RESOURCES_GLINDIRECTDRAWBUFFER_H_
#define GFXDRIVER_GL_RESOURCES_GLINDIRECTDRAWBUFFER_H_

#include "../TypeGL.h"
#include "GLBaseBuffer.h"
#include "Types.h"

namespace GfxDriver {
namespace GL {

class GLBaseIndirectDrawBuffer : public GLBaseBuffer {
 public:
  virtual ~GLBaseIndirectDrawBuffer() {}

  uint32_t numItems() const { return getNumBytes() / getStructByteSize(); }
  virtual uint32_t getStructByteSize() const = 0;

 protected:
  explicit GLBaseIndirectDrawBuffer(const DeviceContextWkPtr& deviceCtxPtr,
                                    GLResourceType rsrcType,
                                    GLBufferType bufferType,
                                    BufferAccessType accessType,
                                    BufferAccessFreq accessFreq)
      : GLBaseBuffer(deviceCtxPtr,
                     rsrcType,
                     bufferType,
                     gl::GL_DRAW_INDIRECT_BUFFER,
                     gl::GL_DRAW_INDIRECT_BUFFER_BINDING,
                     accessType,
                     accessFreq) {}
};

template <typename T>
class GLBaseIndirectDrawTemplateBuffer : public GLBaseIndirectDrawBuffer {
 public:
  virtual ~GLBaseIndirectDrawTemplateBuffer() {}

  uint32_t getStructByteSize() const final { return static_cast<uint32_t>(sizeof(T)); }

  void create(const std::vector<T>& indirectDrawData) {
    GLBaseBuffer::create(&indirectDrawData[0],
                         static_cast<uint64_t>(indirectDrawData.size() * sizeof(T)));
  }

  void create(const void* data, uint64_t numBytes) {
    RUNTIME_EX_ASSERT(numBytes % sizeof(T) == 0,
                      "Cannot allocate an indirect draw buffer of type " +
                          to_string(getResourceType()) + " with " +
                          std::to_string(numBytes) +
                          " bytes. The size of the buffer must be a multiple of " +
                          std::to_string(sizeof(T)));

    GLBaseBuffer::create(data, numBytes);
  }

 protected:
  explicit GLBaseIndirectDrawTemplateBuffer(const DeviceContextWkPtr& deviceCtxPtr,
                                            GLResourceType rsrcType,
                                            GLBufferType bufferType,
                                            BufferAccessType accessType,
                                            BufferAccessFreq accessFreq)
      : GLBaseIndirectDrawBuffer(deviceCtxPtr,
                                 rsrcType,
                                 bufferType,
                                 accessType,
                                 accessFreq) {}

  explicit GLBaseIndirectDrawTemplateBuffer(const DeviceContextWkPtr& deviceCtxPtr,
                                            GLResourceType rsrcType,
                                            GLBufferType bufferType,
                                            uint64_t numBytes,
                                            BufferAccessType accessType,
                                            BufferAccessFreq accessFreq)
      : GLBaseIndirectDrawTemplateBuffer(deviceCtxPtr,
                                         rsrcType,
                                         bufferType,
                                         accessType,
                                         accessFreq) {
    RUNTIME_EX_ASSERT(numBytes % sizeof(T) == 0,
                      "Cannot allocate an indirect draw buffer of type " +
                          to_string(rsrcType) + " with " + std::to_string(numBytes) +
                          " bytes. The size of the buffer must be a multiple of " +
                          std::to_string(sizeof(T)));

    GLBaseBuffer::create(nullptr, numBytes);
  }

  explicit GLBaseIndirectDrawTemplateBuffer(const DeviceContextWkPtr& deviceCtxPtr,
                                            GLResourceType rsrcType,
                                            GLBufferType bufferType,
                                            const std::vector<T>& items,
                                            BufferAccessType accessType,
                                            BufferAccessFreq accessFreq)
      : GLBaseIndirectDrawTemplateBuffer(deviceCtxPtr,
                                         rsrcType,
                                         bufferType,
                                         accessType,
                                         accessFreq) {
    create(items);
  }
};

class GLIndirectDrawVertexBuffer
    : public GLBaseIndirectDrawTemplateBuffer<IndirectDrawVertexData> {
 public:
  ~GLIndirectDrawVertexBuffer() {}

 private:
  explicit GLIndirectDrawVertexBuffer(
      const DeviceContextWkPtr& deviceCtxPtr,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  explicit GLIndirectDrawVertexBuffer(
      const DeviceContextWkPtr& deviceCtxPtr,
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  explicit GLIndirectDrawVertexBuffer(
      const DeviceContextWkPtr& deviceCtxPtr,
      const std::vector<IndirectDrawVertexData>& items,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  friend class ::GfxDriver::GL::GLResourceManager;
};

class GLIndirectDrawIndexBuffer
    : public GLBaseIndirectDrawTemplateBuffer<IndirectDrawIndexData> {
 public:
  ~GLIndirectDrawIndexBuffer() {}

 private:
  explicit GLIndirectDrawIndexBuffer(
      const DeviceContextWkPtr& deviceCtxPtr,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  explicit GLIndirectDrawIndexBuffer(
      const DeviceContextWkPtr& deviceCtxPtr,
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  explicit GLIndirectDrawIndexBuffer(
      const DeviceContextWkPtr& deviceCtxPtr,
      const std::vector<IndirectDrawIndexData>& items,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  friend class ::GfxDriver::GL::GLResourceManager;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLINDIRECTDRAWBUFFER_H_
