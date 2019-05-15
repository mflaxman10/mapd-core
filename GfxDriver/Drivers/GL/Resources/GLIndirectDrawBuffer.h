#ifndef GFXDRIVER_GL_RESOURCES_GLINDIRECTDRAWBUFFER_H_
#define GFXDRIVER_GL_RESOURCES_GLINDIRECTDRAWBUFFER_H_

#include "../TypeGL.h"
#include "GLBaseBuffer.h"
#include "Types.h"

namespace GfxDriver {
namespace GL {

class GLBaseIndirectDrawBuffer : public GLBaseBuffer {
 public:
  ~GLBaseIndirectDrawBuffer() override {}

  uint32_t numItems() const { return getNumBytes() / getStructByteSize(); }
  virtual uint32_t getStructByteSize() const = 0;

 protected:
  explicit GLBaseIndirectDrawBuffer(const DeviceContext& deviceCtx,
                                    GLResourceType rsrcType,
                                    GLBufferType bufferType,
                                    BufferAccessType accessType,
                                    BufferAccessFreq accessFreq)
      : GLBaseBuffer(deviceCtx,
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
  ~GLBaseIndirectDrawTemplateBuffer() override {}

  uint32_t getStructByteSize() const final { return static_cast<uint32_t>(sizeof(T)); }

  void create(const std::vector<T>& indirectDrawData) {
    GLBaseBuffer::create(&indirectDrawData[0],
                         static_cast<uint64_t>(indirectDrawData.size() * sizeof(T)));
  }

  void create(const void* data, uint64_t numBytes) override {
    RUNTIME_EX_ASSERT(numBytes % sizeof(T) == 0,
                      "Cannot allocate an indirect draw buffer of type " +
                          to_string(getResourceType()) + " with " +
                          std::to_string(numBytes) +
                          " bytes. The size of the buffer must be a multiple of " +
                          std::to_string(sizeof(T)));

    GLBaseBuffer::create(data, numBytes);
  }

 protected:
  explicit GLBaseIndirectDrawTemplateBuffer(const DeviceContext& deviceCtx,
                                            GLResourceType rsrcType,
                                            GLBufferType bufferType,
                                            BufferAccessType accessType,
                                            BufferAccessFreq accessFreq)
      : GLBaseIndirectDrawBuffer(deviceCtx,
                                 rsrcType,
                                 bufferType,
                                 accessType,
                                 accessFreq) {}

  explicit GLBaseIndirectDrawTemplateBuffer(const DeviceContext& deviceCtx,
                                            GLResourceType rsrcType,
                                            GLBufferType bufferType,
                                            uint64_t numBytes,
                                            BufferAccessType accessType,
                                            BufferAccessFreq accessFreq)
      : GLBaseIndirectDrawTemplateBuffer(deviceCtx,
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

  explicit GLBaseIndirectDrawTemplateBuffer(const DeviceContext& deviceCtx,
                                            GLResourceType rsrcType,
                                            GLBufferType bufferType,
                                            const std::vector<T>& items,
                                            BufferAccessType accessType,
                                            BufferAccessFreq accessFreq)
      : GLBaseIndirectDrawTemplateBuffer(deviceCtx,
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
  ~GLIndirectDrawVertexBuffer() override {}

 private:
  explicit GLIndirectDrawVertexBuffer(
      const DeviceContext& deviceCtx,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  explicit GLIndirectDrawVertexBuffer(
      const DeviceContext& deviceCtx,
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  explicit GLIndirectDrawVertexBuffer(
      const DeviceContext& deviceCtx,
      const std::vector<IndirectDrawVertexData>& items,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  friend class ::GfxDriver::GL::GLResourceManager;
};

class GLIndirectDrawIndexBuffer
    : public GLBaseIndirectDrawTemplateBuffer<IndirectDrawIndexData> {
 public:
  ~GLIndirectDrawIndexBuffer() override {}

 private:
  explicit GLIndirectDrawIndexBuffer(
      const DeviceContext& deviceCtx,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  explicit GLIndirectDrawIndexBuffer(
      const DeviceContext& deviceCtx,
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  explicit GLIndirectDrawIndexBuffer(
      const DeviceContext& deviceCtx,
      const std::vector<IndirectDrawIndexData>& items,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  friend class ::GfxDriver::GL::GLResourceManager;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLINDIRECTDRAWBUFFER_H_
