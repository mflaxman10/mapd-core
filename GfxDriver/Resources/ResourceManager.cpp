#include "GfxDriver/Resources/ResourceManager.h"

#include "GfxDriver/Resources/IndexBuffer.h"
#include "GfxDriver/Resources/IndirectDrawBuffer.h"
#include "GfxDriver/Resources/ShaderStorageBuffer.h"
#include "GfxDriver/Resources/UniformBuffer.h"
#include "GfxDriver/Resources/VertexBuffer.h"

#include "GfxDriver/Drivers/GL/Resources/GLPixelBuffer2d.h"

namespace GfxDriver {

BufferWrapper* ResourceManager::createBuffer(BufferType buffer_type,
                                             const std::string& resource_tracking_string,
                                             BufferAccessType access_type,
                                             BufferAccessFreq access_freq) {
  auto buffer =
      createBaseBuffer(resource_tracking_string, buffer_type, access_type, access_freq);
  BufferWrapper* buffer_wrapper = nullptr;
  switch (buffer_type) {
    case BufferType::kVertexBuffer:
      buffer_wrapper = new VertexBuffer(buffer);
      break;
    case BufferType::kShaderStorageBuffer:
      buffer_wrapper = new ShaderStorageBuffer(buffer);
      break;
    case BufferType::kIndirectDrawVertexBuffer:
      buffer_wrapper = new IndirectDrawVertexBuffer(buffer);
      break;
    case BufferType::kIndirectDrawIndexBuffer:
      buffer_wrapper = new IndirectDrawIndexBuffer(buffer);
      break;
    default:
      CHECK(false) << "Unsupported BufferType (" << to_string(buffer_type)
                   << ") in unsized createBuffer";
  }
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

BufferWrapper* ResourceManager::createBuffer(BufferType buffer_type,
                                             const std::string& resource_tracking_string,
                                             uint64_t num_bytes,
                                             BufferAccessType access_type,
                                             BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(
      resource_tracking_string, buffer_type, num_bytes, access_type, access_freq);
  BufferWrapper* buffer_wrapper = nullptr;
  switch (buffer_type) {
    case BufferType::kVertexBuffer:
      buffer_wrapper = new VertexBuffer(buffer);
      break;
    case BufferType::kUniformBuffer:
      buffer_wrapper = new UniformBuffer(buffer);
      break;
    case BufferType::kShaderStorageBuffer:
      buffer_wrapper = new ShaderStorageBuffer(buffer);
      break;
    case BufferType::kIndirectDrawVertexBuffer:
      buffer_wrapper = new IndirectDrawVertexBuffer(buffer);
      break;
    case BufferType::kIndirectDrawIndexBuffer:
      buffer_wrapper = new IndirectDrawIndexBuffer(buffer);
      break;
    default:
      CHECK(false) << "Unsupported BufferType (" << to_string(buffer_type)
                   << ") in sized createBuffer";
  }
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

IndexBuffer* ResourceManager::createIndexBuffer(
    const std::string& resource_tracking_string,
    IndexBufferDataType data_type,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(
      resource_tracking_string, BufferType::kIndexBuffer, access_type, access_freq);
  auto buffer_wrapper = new IndexBuffer(buffer, data_type);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

IndexBuffer* ResourceManager::createIndexBuffer(
    const std::string& resource_tracking_string,
    uint64_t num_bytes,
    IndexBufferDataType data_type,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(resource_tracking_string,
                                 BufferType::kIndexBuffer,
                                 num_bytes,
                                 access_type,
                                 access_freq);
  auto buffer_wrapper = new IndexBuffer(buffer, data_type);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

IndexBuffer* ResourceManager::createIndexBuffer(
    const std::string& resource_tracking_string,
    const std::vector<uint16_t>& items,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(
      resource_tracking_string, BufferType::kIndexBuffer, access_type, access_freq);
  auto buffer_wrapper = new IndexBuffer(buffer, items);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

IndexBuffer* ResourceManager::createIndexBuffer(
    const std::string& resource_tracking_string,
    const std::vector<uint32_t>& items,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(
      resource_tracking_string, BufferType::kIndexBuffer, access_type, access_freq);
  auto buffer_wrapper = new IndexBuffer(buffer, items);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

IndirectDrawVertexBuffer* ResourceManager::createIndirectDrawVertexBuffer(
    const std::string& resource_tracking_string,
    const std::vector<IndirectDrawVertexData>& items,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(resource_tracking_string,
                                 BufferType::kIndirectDrawVertexBuffer,
                                 access_type,
                                 access_freq);
  auto buffer_wrapper = new IndirectDrawVertexBuffer(buffer, items);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

IndirectDrawIndexBuffer* ResourceManager::createIndirectDrawIndexBuffer(
    const std::string& resource_tracking_string,
    const std::vector<IndirectDrawIndexData>& items,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(resource_tracking_string,
                                 BufferType::kIndirectDrawIndexBuffer,
                                 access_type,
                                 access_freq);
  auto buffer_wrapper = new IndirectDrawIndexBuffer(buffer, items);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

BufferWrapper* ResourceManager::createPixelBuffer(
    const std::string& resource_tracking_string,
    uint32_t width,
    uint32_t height,
    PixelFormat pixel_format,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(resource_tracking_string,
                                 BufferType::kPixelBuffer,
                                 BufferAccessType::kHostVisible,
                                 access_freq);
  auto buffer_wrapper =
      new GL::GLPixelBuffer2d(buffer, width, height, pixel_format, nullptr);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

BufferWrapper* ResourceManager::createPixelBuffer(
    const std::string& resource_tracking_string,
    uint32_t width,
    uint32_t height,
    PixelFormat pixel_format,
    void* pixel_data,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(resource_tracking_string,
                                 BufferType::kPixelBuffer,
                                 BufferAccessType::kHostVisible,
                                 access_freq);
  auto buffer_wrapper =
      new GL::GLPixelBuffer2d(buffer, width, height, pixel_format, pixel_data);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

void ResourceManager::destroyBuffer(BufferWrapper* buffer_wrapper) {
  CHECK(buffer_wrapper);
  CHECK(buffer_wrapper->buffer_);
  // must delete wrapper first as the destructors do Buffer cleanup
  auto buffer = buffer_wrapper->buffer_;
  delete buffer_wrapper;
  // then destroy the underlying buffer
  destroyBaseBuffer(buffer);
}

}  // namespace GfxDriver
