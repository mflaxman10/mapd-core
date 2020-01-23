#include "GfxDriver/Resources/IndirectDrawBuffer.h"

namespace GfxDriver {

IndirectDrawVertexBuffer::IndirectDrawVertexBuffer(Buffer* buffer)
    : BaseIndirectDrawTemplateBuffer<IndirectDrawVertexData>(buffer) {}

IndirectDrawVertexBuffer::IndirectDrawVertexBuffer(
    Buffer* buffer,
    const std::vector<IndirectDrawVertexData>& items)
    : BaseIndirectDrawTemplateBuffer<IndirectDrawVertexData>(buffer, items) {}

IndirectDrawIndexBuffer::IndirectDrawIndexBuffer(Buffer* buffer)
    : BaseIndirectDrawTemplateBuffer<IndirectDrawIndexData>(buffer) {}

IndirectDrawIndexBuffer::IndirectDrawIndexBuffer(
    Buffer* buffer,
    const std::vector<IndirectDrawIndexData>& items)
    : BaseIndirectDrawTemplateBuffer<IndirectDrawIndexData>(buffer, items) {}

}  // namespace GfxDriver
