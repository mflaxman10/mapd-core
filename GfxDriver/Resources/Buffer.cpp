#include "GfxDriver/Resources/Buffer.h"

#include "GfxDriver/RenderError.h"

namespace gfx {

namespace {

ResourceType resource_type_from_buffer_type(BufferType buffer_type) {
  switch (buffer_type) {
    case BufferType::kVertexBuffer:
      return ResourceType::kVertexBuffer;
    case BufferType::kPixelBuffer:
      return ResourceType::kPixelBuffer;
    case BufferType::kUniformBuffer:
      return ResourceType::kUniformBuffer;
    case BufferType::kIndexBuffer:
      return ResourceType::kIndexBuffer;
    case BufferType::kIndirectDrawVertexBuffer:
      return ResourceType::kIndirectDrawVertexBuffer;
    case BufferType::kIndirectDrawIndexBuffer:
      return ResourceType::kIndirectDrawIndexBuffer;
    case BufferType::kShaderStorageBuffer:
      return ResourceType::kShaderStorageBuffer;
    case BufferType::kAccelerationStructureBuffer:
      return ResourceType::kAccelerationStructureBuffer;
    case BufferType::kShaderBindingTableBuffer:
      return ResourceType::kShaderBindingTableBuffer;
    case BufferType::kSlabWrapperBuffer:
      return ResourceType::kSlabWrapperBuffer;
    case BufferType::kUnspecified:
      return ResourceType::kBaseBuffer;
    case BufferType::kCOUNT:
      break;
  }
  UNREACHABLE();
  return ResourceType{0};
}

}  // namespace

Buffer::Buffer(const DeviceContext& device_ctx,
               std::string_view resource_tracking_string,
               const BufferCreateInfo& create_info)
    : Resource(device_ctx,
               resource_tracking_string,
               resource_type_from_buffer_type(create_info.buffer_type))
    , resource_handle_{0}
    , state_{create_info} {
  // need to set the size to 0 here as nothing is actually allocated yet. If the
  // create_info has a size specified, derived classes should do the appropriate
  // allocation in their own constructors and set the resulting size post the allocation.
  state_.size = 0;
}

Buffer::~Buffer() {}

}  // namespace gfx
