#include <GfxDriver/RenderError.h>

#include "VertexArray.h"

namespace GfxDriver {

VertexArray::VertexArray(const DeviceContext& deviceCtx)
    : Resource(deviceCtx, ResourceType::kVertexArray) {}

VertexArray::~VertexArray() {}

}  // namespace GfxDriver
