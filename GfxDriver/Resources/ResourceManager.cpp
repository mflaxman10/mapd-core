#include "GfxDriver/Resources/ResourceManager.h"

#include "GfxDriver/Resources/Buffer.h"
#include "GfxDriver/Resources/IndexBuffer.h"
#include "GfxDriver/Resources/IndirectDrawBuffer.h"
#include "GfxDriver/Resources/ShaderStorageBuffer.h"
#include "GfxDriver/Resources/UniformBuffer.h"
#include "GfxDriver/Resources/VertexBuffer.h"

#include "GfxDriver/Drivers/GL/Resources/GLPixelBuffer2d.h"

namespace GfxDriver {

resource_ptr<BufferWrapper> ResourceManager::createBuffer(
    BufferType buffer_type,
    const std::string& resource_tracking_string,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer =
      createBaseBuffer(resource_tracking_string, buffer_type, access_type, access_freq);
  resource_ptr<BufferWrapper> buffer_wrapper;
  switch (buffer_type) {
    case BufferType::kVertexBuffer:
      buffer_wrapper = make_resource_ptr<BufferWrapper, VertexBuffer>(std::move(buffer));
      break;
    case BufferType::kShaderStorageBuffer:
      buffer_wrapper =
          make_resource_ptr<BufferWrapper, ShaderStorageBuffer>(std::move(buffer));
      break;
    case BufferType::kIndirectDrawVertexBuffer:
      buffer_wrapper =
          make_resource_ptr<BufferWrapper, IndirectDrawVertexBuffer>(std::move(buffer));
      break;
    case BufferType::kIndirectDrawIndexBuffer:
      buffer_wrapper =
          make_resource_ptr<BufferWrapper, IndirectDrawIndexBuffer>(std::move(buffer));
      break;
    default:
      CHECK(false) << "Unsupported BufferType (" << to_string(buffer_type)
                   << ") in unsized createBuffer";
  }
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<BufferWrapper> ResourceManager::createBuffer(
    BufferType buffer_type,
    const std::string& resource_tracking_string,
    uint64_t num_bytes,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(
      resource_tracking_string, buffer_type, num_bytes, access_type, access_freq);
  resource_ptr<BufferWrapper> buffer_wrapper;
  switch (buffer_type) {
    case BufferType::kVertexBuffer:
      buffer_wrapper = make_resource_ptr<BufferWrapper, VertexBuffer>(std::move(buffer));
      break;
    case BufferType::kUniformBuffer:
      buffer_wrapper = make_resource_ptr<BufferWrapper, UniformBuffer>(std::move(buffer));
      break;
    case BufferType::kShaderStorageBuffer:
      buffer_wrapper =
          make_resource_ptr<BufferWrapper, ShaderStorageBuffer>(std::move(buffer));
      break;
    case BufferType::kIndirectDrawVertexBuffer:
      buffer_wrapper =
          make_resource_ptr<BufferWrapper, IndirectDrawVertexBuffer>(std::move(buffer));
      break;
    case BufferType::kIndirectDrawIndexBuffer:
      buffer_wrapper =
          make_resource_ptr<BufferWrapper, IndirectDrawIndexBuffer>(std::move(buffer));
      break;
    default:
      CHECK(false) << "Unsupported BufferType (" << to_string(buffer_type)
                   << ") in sized createBuffer";
  }
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<BufferWrapper> ResourceManager::createIndexBuffer(
    const std::string& resource_tracking_string,
    IndexBufferDataType data_type,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(
      resource_tracking_string, BufferType::kIndexBuffer, access_type, access_freq);
  auto buffer_wrapper =
      make_resource_ptr<BufferWrapper, IndexBuffer>(std::move(buffer), data_type);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<BufferWrapper> ResourceManager::createIndexBuffer(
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
  auto buffer_wrapper =
      make_resource_ptr<BufferWrapper, IndexBuffer>(std::move(buffer), data_type);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<BufferWrapper> ResourceManager::createIndexBuffer(
    const std::string& resource_tracking_string,
    const std::vector<uint16_t>& items,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(
      resource_tracking_string, BufferType::kIndexBuffer, access_type, access_freq);
  auto buffer_wrapper =
      make_resource_ptr<BufferWrapper, IndexBuffer>(std::move(buffer), items);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<BufferWrapper> ResourceManager::createIndexBuffer(
    const std::string& resource_tracking_string,
    const std::vector<uint32_t>& items,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(
      resource_tracking_string, BufferType::kIndexBuffer, access_type, access_freq);
  auto buffer_wrapper =
      make_resource_ptr<BufferWrapper, IndexBuffer>(std::move(buffer), items);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<BufferWrapper> ResourceManager::createIndirectDrawVertexBuffer(
    const std::string& resource_tracking_string,
    const std::vector<IndirectDrawVertexData>& items,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(resource_tracking_string,
                                 BufferType::kIndirectDrawVertexBuffer,
                                 access_type,
                                 access_freq);
  auto buffer_wrapper = make_resource_ptr<BufferWrapper, IndirectDrawVertexBuffer>(
      std::move(buffer), items);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<BufferWrapper> ResourceManager::createIndirectDrawIndexBuffer(
    const std::string& resource_tracking_string,
    const std::vector<IndirectDrawIndexData>& items,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(resource_tracking_string,
                                 BufferType::kIndirectDrawIndexBuffer,
                                 access_type,
                                 access_freq);
  auto buffer_wrapper =
      make_resource_ptr<BufferWrapper, IndirectDrawIndexBuffer>(std::move(buffer), items);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<BufferWrapper> ResourceManager::createPixelBuffer(
    const std::string& resource_tracking_string,
    uint32_t width,
    uint32_t height,
    PixelFormat pixel_format,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(resource_tracking_string,
                                 BufferType::kPixelBuffer,
                                 BufferAccessType::kHostVisible,
                                 access_freq);
  auto buffer_wrapper = make_resource_ptr<BufferWrapper, GL::GLPixelBuffer2d>(
      std::move(buffer), width, height, pixel_format, nullptr);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<BufferWrapper> ResourceManager::createPixelBuffer(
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
  auto buffer_wrapper = make_resource_ptr<BufferWrapper, GL::GLPixelBuffer2d>(
      std::move(buffer), width, height, pixel_format, pixel_data);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

void ResourceManager::destroyBuffer(resource_ptr<BufferWrapper> buffer_wrapper) {
  CHECK(buffer_wrapper);
  CHECK(buffer_wrapper->buffer_);
  destroyBaseBuffer(std::move(buffer_wrapper->buffer_));
  unlockResourcePtr<BufferWrapper>(buffer_wrapper);
}

void ResourceManager::releaseSharedBuffer(
    shared_resource_ptr<BufferWrapper> buffer_wrapper) {
  CHECK(buffer_wrapper);
  CHECK(buffer_wrapper->buffer_);
  if (buffer_wrapper.use_count() == 1) {
    destroyBaseBuffer(std::move(buffer_wrapper->buffer_));
    unlockSharedResourcePtr<BufferWrapper>(buffer_wrapper);
  }
}

}  // namespace GfxDriver
