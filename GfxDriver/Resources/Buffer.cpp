#include <GfxDriver/RenderError.h>

#include "Buffer.h"

namespace GfxDriver {

Buffer::Buffer(const DeviceContext& deviceCtx,
               ResourceType rsrcType,
               BufferType bufferType)
    : Resource(deviceCtx, rsrcType), buffer_type_(bufferType), resource_handle_(0) {}

Buffer::~Buffer() {}

}  // namespace GfxDriver
