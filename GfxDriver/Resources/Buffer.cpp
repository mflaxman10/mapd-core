#include "GfxDriver/Resources/Buffer.h"

#include "GfxDriver/RenderError.h"

namespace GfxDriver {

Buffer::Buffer(const DeviceContext& device_ctx,
               ResourceType rsrc_type,
               BufferType buffer_type)
    : Resource(device_ctx, rsrc_type), buffer_type_(buffer_type), resource_handle_(0) {}

Buffer::~Buffer() {}

}  // namespace GfxDriver
