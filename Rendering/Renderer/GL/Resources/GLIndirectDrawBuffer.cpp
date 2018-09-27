#include "GLIndirectDrawBuffer.h"

namespace Rendering {
namespace GL {

GLIndirectDrawVertexBuffer::GLIndirectDrawVertexBuffer(
    const DeviceContextWkPtr& deviceCtxPtr,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq)
    : GLBaseIndirectDrawTemplateBuffer<IndirectDrawVertexData>(
          deviceCtxPtr,
          GLResourceType::INDIRECT_DRAW_VERTEX_BUFFER,
          GLBufferType::INDIRECT_DRAW_VERTEX_BUFFER,
          accessType,
          accessFreq) {}

GLIndirectDrawVertexBuffer::GLIndirectDrawVertexBuffer(
    const DeviceContextWkPtr& deviceCtxPtr,
    uint64_t numBytes,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq)
    : GLBaseIndirectDrawTemplateBuffer<IndirectDrawVertexData>(
          deviceCtxPtr,
          GLResourceType::INDIRECT_DRAW_VERTEX_BUFFER,
          GLBufferType::INDIRECT_DRAW_VERTEX_BUFFER,
          numBytes,
          accessType,
          accessFreq) {}

GLIndirectDrawVertexBuffer::GLIndirectDrawVertexBuffer(
    const DeviceContextWkPtr& deviceCtxPtr,
    const std::vector<IndirectDrawVertexData>& items,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq)
    : GLBaseIndirectDrawTemplateBuffer<IndirectDrawVertexData>(
          deviceCtxPtr,
          GLResourceType::INDIRECT_DRAW_VERTEX_BUFFER,
          GLBufferType::INDIRECT_DRAW_VERTEX_BUFFER,
          items,
          accessType,
          accessFreq) {}

GLIndirectDrawIndexBuffer::GLIndirectDrawIndexBuffer(
    const DeviceContextWkPtr& deviceCtxPtr,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq)
    : GLBaseIndirectDrawTemplateBuffer<IndirectDrawIndexData>(
          deviceCtxPtr,
          GLResourceType::INDIRECT_DRAW_INDEX_BUFFER,
          GLBufferType::INDIRECT_DRAW_INDEX_BUFFER,
          accessType,
          accessFreq) {}

GLIndirectDrawIndexBuffer::GLIndirectDrawIndexBuffer(
    const DeviceContextWkPtr& deviceCtxPtr,
    uint64_t numBytes,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq)
    : GLBaseIndirectDrawTemplateBuffer<IndirectDrawIndexData>(
          deviceCtxPtr,
          GLResourceType::INDIRECT_DRAW_INDEX_BUFFER,
          GLBufferType::INDIRECT_DRAW_INDEX_BUFFER,
          numBytes,
          accessType,
          accessFreq) {}

GLIndirectDrawIndexBuffer::GLIndirectDrawIndexBuffer(
    const DeviceContextWkPtr& deviceCtxPtr,
    const std::vector<IndirectDrawIndexData>& items,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq)
    : GLBaseIndirectDrawTemplateBuffer<IndirectDrawIndexData>(
          deviceCtxPtr,
          GLResourceType::INDIRECT_DRAW_INDEX_BUFFER,
          GLBufferType::INDIRECT_DRAW_INDEX_BUFFER,
          items,
          accessType,
          accessFreq) {}

}  // namespace GL
}  // namespace Rendering
