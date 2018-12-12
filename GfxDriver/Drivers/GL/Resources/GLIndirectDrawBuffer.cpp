#include "GLIndirectDrawBuffer.h"

namespace GfxDriver {
namespace GL {

GLIndirectDrawVertexBuffer::GLIndirectDrawVertexBuffer(const DeviceContext& deviceCtx,
                                                       BufferAccessType accessType,
                                                       BufferAccessFreq accessFreq)
    : GLBaseIndirectDrawTemplateBuffer<IndirectDrawVertexData>(
          deviceCtx,
          GLResourceType::INDIRECT_DRAW_VERTEX_BUFFER,
          GLBufferType::INDIRECT_DRAW_VERTEX_BUFFER,
          accessType,
          accessFreq) {}

GLIndirectDrawVertexBuffer::GLIndirectDrawVertexBuffer(const DeviceContext& deviceCtx,
                                                       uint64_t numBytes,
                                                       BufferAccessType accessType,
                                                       BufferAccessFreq accessFreq)
    : GLBaseIndirectDrawTemplateBuffer<IndirectDrawVertexData>(
          deviceCtx,
          GLResourceType::INDIRECT_DRAW_VERTEX_BUFFER,
          GLBufferType::INDIRECT_DRAW_VERTEX_BUFFER,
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
          GLResourceType::INDIRECT_DRAW_VERTEX_BUFFER,
          GLBufferType::INDIRECT_DRAW_VERTEX_BUFFER,
          items,
          accessType,
          accessFreq) {}

GLIndirectDrawIndexBuffer::GLIndirectDrawIndexBuffer(const DeviceContext& deviceCtx,
                                                     BufferAccessType accessType,
                                                     BufferAccessFreq accessFreq)
    : GLBaseIndirectDrawTemplateBuffer<IndirectDrawIndexData>(
          deviceCtx,
          GLResourceType::INDIRECT_DRAW_INDEX_BUFFER,
          GLBufferType::INDIRECT_DRAW_INDEX_BUFFER,
          accessType,
          accessFreq) {}

GLIndirectDrawIndexBuffer::GLIndirectDrawIndexBuffer(const DeviceContext& deviceCtx,
                                                     uint64_t numBytes,
                                                     BufferAccessType accessType,
                                                     BufferAccessFreq accessFreq)
    : GLBaseIndirectDrawTemplateBuffer<IndirectDrawIndexData>(
          deviceCtx,
          GLResourceType::INDIRECT_DRAW_INDEX_BUFFER,
          GLBufferType::INDIRECT_DRAW_INDEX_BUFFER,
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
          GLResourceType::INDIRECT_DRAW_INDEX_BUFFER,
          GLBufferType::INDIRECT_DRAW_INDEX_BUFFER,
          items,
          accessType,
          accessFreq) {}

}  // namespace GL
}  // namespace GfxDriver
