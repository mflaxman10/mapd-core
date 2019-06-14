#include "GLIndirectDrawBuffer.h"

namespace GfxDriver {
namespace GL {

GLIndirectDrawVertexBuffer::GLIndirectDrawVertexBuffer(const DeviceContext& deviceCtx,
                                                       BufferAccessType accessType,
                                                       BufferAccessFreq accessFreq)
    : GLBaseIndirectDrawTemplateBuffer<IndirectDrawVertexData>(
          deviceCtx,
          ResourceType::kIndirectDrawVertexBuffer,
          BufferType::kIndirectDrawVertexBuffer,
          accessType,
          accessFreq) {}

GLIndirectDrawVertexBuffer::GLIndirectDrawVertexBuffer(const DeviceContext& deviceCtx,
                                                       uint64_t numBytes,
                                                       BufferAccessType accessType,
                                                       BufferAccessFreq accessFreq)
    : GLBaseIndirectDrawTemplateBuffer<IndirectDrawVertexData>(
          deviceCtx,
          ResourceType::kIndirectDrawVertexBuffer,
          BufferType::kIndirectDrawVertexBuffer,
          numBytes,
          accessType,
          accessFreq) {}

GLIndirectDrawVertexBuffer::GLIndirectDrawVertexBuffer(
    const DeviceContext& deviceCtx,
    const std::vector<IndirectDrawVertexData>& items,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq)
    : GLBaseIndirectDrawTemplateBuffer<IndirectDrawVertexData>(
          deviceCtx,
          ResourceType::kIndirectDrawVertexBuffer,
          BufferType::kIndirectDrawVertexBuffer,
          items,
          accessType,
          accessFreq) {}

GLIndirectDrawIndexBuffer::GLIndirectDrawIndexBuffer(const DeviceContext& deviceCtx,
                                                     BufferAccessType accessType,
                                                     BufferAccessFreq accessFreq)
    : GLBaseIndirectDrawTemplateBuffer<IndirectDrawIndexData>(
          deviceCtx,
          ResourceType::kIndirectDrawIndexBuffer,
          BufferType::kIndirectDrawIndexBuffer,
          accessType,
          accessFreq) {}

GLIndirectDrawIndexBuffer::GLIndirectDrawIndexBuffer(const DeviceContext& deviceCtx,
                                                     uint64_t numBytes,
                                                     BufferAccessType accessType,
                                                     BufferAccessFreq accessFreq)
    : GLBaseIndirectDrawTemplateBuffer<IndirectDrawIndexData>(
          deviceCtx,
          ResourceType::kIndirectDrawIndexBuffer,
          BufferType::kIndirectDrawIndexBuffer,
          numBytes,
          accessType,
          accessFreq) {}

GLIndirectDrawIndexBuffer::GLIndirectDrawIndexBuffer(
    const DeviceContext& deviceCtx,
    const std::vector<IndirectDrawIndexData>& items,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq)
    : GLBaseIndirectDrawTemplateBuffer<IndirectDrawIndexData>(
          deviceCtx,
          ResourceType::kIndirectDrawIndexBuffer,
          BufferType::kIndirectDrawIndexBuffer,
          items,
          accessType,
          accessFreq) {}

}  // namespace GL
}  // namespace GfxDriver
