#include "GfxDriver/Resources/IndirectDrawBuffer.h"

namespace gfx {

IndirectDrawVertexBuffer::IndirectDrawVertexBuffer(
    std::string_view resource_tracking_string,
    BufferAllocatorShPtr buffer_allocator,
    const BufferCreateInfo& create_info,
    std::optional<LoggingCallback> oom_logging_cb)
    : BaseIndirectDrawTemplateBuffer<IndirectDrawVertexData>(resource_tracking_string,
                                                             std::move(buffer_allocator),
                                                             create_info,
                                                             oom_logging_cb) {}

// TODO: UNUSED??
// IndirectDrawVertexBuffer::IndirectDrawVertexBuffer(
//     resource_ptr<Buffer> buffer,
//     const std::vector<IndirectDrawVertexData>& items)
//     : BaseIndirectDrawTemplateBuffer<IndirectDrawVertexData>(std::move(buffer), items)
//     {}

IndirectDrawIndexBuffer::IndirectDrawIndexBuffer(
    std::string_view resource_tracking_string,
    BufferAllocatorShPtr buffer_allocator,
    const BufferCreateInfo& create_info,
    std::optional<LoggingCallback> oom_logging_cb)
    : BaseIndirectDrawTemplateBuffer<IndirectDrawIndexData>(resource_tracking_string,
                                                            std::move(buffer_allocator),
                                                            create_info,
                                                            oom_logging_cb) {}
// TODO: UNUSED??
// IndirectDrawIndexBuffer::IndirectDrawIndexBuffer(
//     resource_ptr<Buffer> buffer,
//     const std::vector<IndirectDrawIndexData>& items)
//     : BaseIndirectDrawTemplateBuffer<IndirectDrawIndexData>(std::move(buffer), items)
//     {}

}  // namespace gfx
