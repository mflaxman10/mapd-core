#include "GfxDriver/Resources/Buffer.h"

#include "GfxDriver/RenderError.h"

namespace GfxDriver {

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
    case BufferType::kCOUNT:
      break;
  }
  CHECK(false);
  return ResourceType{0};
}

}  // namespace

Buffer::Buffer(const DeviceContext& device_ctx, BufferType buffer_type)
    : Resource(device_ctx, resource_type_from_buffer_type(buffer_type))
    , buffer_type_(buffer_type)
    , resource_handle_(0) {}

Buffer::~Buffer() {}

}  // namespace GfxDriver
