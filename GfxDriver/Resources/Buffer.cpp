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
    case BufferType::kTransferSource:
      return ResourceType::kBaseBuffer;
    case BufferType::kTransferDestination:
      return ResourceType::kBaseBuffer;
    case BufferType::kCOUNT:
      break;
  }
  UNREACHABLE();
  return ResourceType{0};
}

}  // namespace

Buffer::Buffer(const DeviceContext& device_ctx,
               BufferType buffer_type,
               BufferAccessType access_type,
               BufferAccessFreq access_freq)
    : Resource(device_ctx, resource_type_from_buffer_type(buffer_type))
    , buffer_type_(buffer_type)
    , resource_handle_(0)
    , access_type_(access_type)
    , access_freq_(access_freq) {}

Buffer::~Buffer() {}

}  // namespace gfx
