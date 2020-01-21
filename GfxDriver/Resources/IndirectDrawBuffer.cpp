#include "GfxDriver/Resources/IndirectDrawBuffer.h"

namespace GfxDriver {

IndirectDrawVertexBuffer::IndirectDrawVertexBuffer(resource_ptr<Buffer> buffer)
    : BaseIndirectDrawTemplateBuffer<IndirectDrawVertexData>(std::move(buffer)) {}

IndirectDrawVertexBuffer::IndirectDrawVertexBuffer(
    resource_ptr<Buffer> buffer,
    const std::vector<IndirectDrawVertexData>& items)
    : BaseIndirectDrawTemplateBuffer<IndirectDrawVertexData>(std::move(buffer), items) {}

IndirectDrawIndexBuffer::IndirectDrawIndexBuffer(resource_ptr<Buffer> buffer)
    : BaseIndirectDrawTemplateBuffer<IndirectDrawIndexData>(std::move(buffer)) {}

IndirectDrawIndexBuffer::IndirectDrawIndexBuffer(
    resource_ptr<Buffer> buffer,
    const std::vector<IndirectDrawIndexData>& items)
    : BaseIndirectDrawTemplateBuffer<IndirectDrawIndexData>(std::move(buffer), items) {}

}  // namespace GfxDriver
