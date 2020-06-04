#include "GfxDriver/Drivers/Vulkan/Resources/VulkanBaseBuffer.h"

#include "GfxDriver/Drivers/Vulkan/Commands/StagingContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanMemoryMgr.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
#include "Shared/scope.h"

namespace gfx {

namespace {

VkFlags buffer_type_to_usage_bits(BufferType buffer_type) {
  switch (buffer_type) {
    case BufferType::kVertexBuffer:
      return VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    case BufferType::kUniformBuffer:
      return VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    case BufferType::kIndexBuffer:
      return VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    case BufferType::kIndirectDrawVertexBuffer:
    case BufferType::kIndirectDrawIndexBuffer:
      return VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    case BufferType::kShaderStorageBuffer:
      return VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    case BufferType::kPixelBuffer:
      CHECK(false) << "PixelBuffers not supported on Vulkan!";
    case BufferType::kTransferSource:
      return VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    case BufferType::kTransferDestination:
      return VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    case BufferType::kCOUNT:
      break;
  }
  CHECK(false) << "Unsupported BufferType!";
  return 0;
}

bool buffer_type_to_enable_export(BufferType buffer_type) {
  switch (buffer_type) {
    case BufferType::kVertexBuffer:
    case BufferType::kUniformBuffer:
    case BufferType::kShaderStorageBuffer:
    case BufferType::kIndexBuffer:
    case BufferType::kIndirectDrawVertexBuffer:
    case BufferType::kIndirectDrawIndexBuffer:
      return false;
    case BufferType::kTransferSource:
    case BufferType::kTransferDestination:
      return false;
    case BufferType::kPixelBuffer:
      CHECK(false) << "PixelBuffers not supported on Vulkan!";
    case BufferType::kCOUNT:
      break;
  }
  CHECK(false) << "Unsupported BufferType!";
  return false;
}

}  // namespace

// TODO(scb): This should not be necessary as that was the purpose of the
// BufferAccessType flags. This needs to be cleaned up
VkFlags buffer_type_to_memory_properties_bits(BufferType buffer_type) {
  switch (buffer_type) {
    case BufferType::kVertexBuffer:
    case BufferType::kIndexBuffer:
    case BufferType::kIndirectDrawVertexBuffer:
    case BufferType::kIndirectDrawIndexBuffer:
      return VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    case BufferType::kUniformBuffer:
    case BufferType::kShaderStorageBuffer:
    case BufferType::kTransferSource:
    case BufferType::kTransferDestination:
      return VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    case BufferType::kPixelBuffer:
      CHECK(false) << "PixelBuffers not supported on Vulkan!";
    case BufferType::kCOUNT:
      break;
  }
  CHECK(false) << "Unsupported BufferType!";
  return 0;
}

VulkanBaseBuffer::VulkanBaseBuffer(const DeviceContext& device_ctx,
                                   BufferType type,
                                   BufferAccessType access_type,
                                   BufferAccessFreq access_freq)
    : Buffer(device_ctx, type)
    , num_bytes_{0}
    , vk_device_memory_{VK_NULL_HANDLE}
    , vk_memory_requirements_({})
    , is_mappable_{access_type == BufferAccessType::kHostVisible}
    , is_mapped_{false} {}

VulkanBaseBuffer::VulkanBaseBuffer(const DeviceContext& device_ctx,
                                   BufferType type,
                                   uint64_t num_bytes,
                                   BufferAccessType access_type,
                                   BufferAccessFreq access_freq)
    : VulkanBaseBuffer(device_ctx, type, access_type, access_freq) {
  create(nullptr, num_bytes);
}

VulkanBaseBuffer::~VulkanBaseBuffer() {
  cleanupResource();
}

void VulkanBaseBuffer::cleanupResourceBase() {
  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());

  // destroy the buffer object
  if (resource_handle_) {
    vkDestroyBuffer(
        vk_device.getHandle(), reinterpret_cast<VkBuffer>(resource_handle_), nullptr);
    resource_handle_ = 0;
  }

  // free up the memory it was using
  if (vk_device_memory_) {
    vk_device.getMemoryManager().free(vk_device_memory_);
    vk_device_memory_ = VK_NULL_HANDLE;
    vk_memory_requirements_ = {};
  }

  makeEmpty();
}

void VulkanBaseBuffer::makeEmpty() {
  resource_handle_ = 0;
  num_bytes_ = 0;
}

void VulkanBaseBuffer::rebuild(const void* data, uint64_t num_bytes) {
  cleanupResourceBase();
  create(data, num_bytes);
}

void VulkanBaseBuffer::create(const void* data, uint64_t num_bytes) {
  if (num_bytes_ != 0) {
    THROW_RUNTIME_EX(
        "Attempting to create an already allocated VulkanBaseBuffer, use rebuild() "
        "instead.");
  }

  CHECK(num_bytes > 0ULL);

  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());

  // create info
  VkBufferCreateInfo buffer_info = {};
  buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  buffer_info.size = num_bytes;
  // TODO(scb): usage flags should be taken directly from BufferAccessType
  buffer_info.usage = buffer_type_to_usage_bits(getType());
  buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

  // create it
  VkResult result = vkCreateBuffer(vk_device.getHandle(),
                                   &buffer_info,
                                   nullptr,
                                   reinterpret_cast<VkBuffer*>(&resource_handle_));
  CHECK_VKRESULT(result, "creating buffer");

  // memory requirements
  vk_memory_requirements_ = {};
  vkGetBufferMemoryRequirements(vk_device.getHandle(),
                                reinterpret_cast<VkBuffer>(resource_handle_),
                                &vk_memory_requirements_);

  // allocate memory
  result =
      vk_device.getMemoryManager().alloc(vk_memory_requirements_,
                                         buffer_type_to_memory_properties_bits(getType()),
                                         buffer_type_to_enable_export(getType()),
                                         &vk_device_memory_);
  CHECK_VKRESULT(result, "allocating buffer memory");

  // bind memory to buffer
  vkBindBufferMemory(vk_device.getHandle(),
                     reinterpret_cast<VkBuffer>(resource_handle_),
                     vk_device_memory_,
                     0);

  num_bytes_ = num_bytes;

  setUsable();

  if (data) {
    updateSubData(data, num_bytes, 0);
  }
}

void VulkanBaseBuffer::updateSubData(const void* data,
                                     uint64_t num_bytes,
                                     uint64_t byte_offset) {
  RUNTIME_EX_ASSERT(byte_offset + num_bytes <= num_bytes_,
                    "Cannot update VulkanBaseBuffer with " + std::to_string(num_bytes) +
                        " bytes starting at byteOffset: " + std::to_string(byte_offset) +
                        " as it would overrun the buffer of " +
                        std::to_string(num_bytes_) + " bytes.");

  VulkanDeviceContext& vk_device =
      static_cast<VulkanDeviceContext&>(*const_cast<DeviceContext*>(&getDeviceContext()));

  // map buffer
  void* buffer_data = nullptr;
  VulkanBaseBuffer* staging_buffer = nullptr;
  if (is_mappable_) {
    map(&buffer_data);
  } else {
    staging_buffer = static_cast<VulkanBaseBuffer*>(
        vk_device.getStagingContext().acquireStagingBuffer(num_bytes));
    CHECK(staging_buffer);
    staging_buffer->map(&buffer_data);
    CHECK(buffer_data);
  }

  ScopeGuard cleanup_mapping = [&] {
    // unmap buffer
    if (is_mappable_) {
      unmap();
    } else {
      vk_device.getStagingContext().releaseStagingBuffer(this);
    }
  };

  // copy data
  void* buffer_sub_data = (void*)((unsigned char*)buffer_data + byte_offset);
  memcpy(buffer_sub_data, data, num_bytes);
}

void VulkanBaseBuffer::map(void** data) {
  CHECK(buffer_type_to_memory_properties_bits(getType()) &
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
  const VulkanDeviceContext* vk_device =
      static_cast<const VulkanDeviceContext*>(&getDeviceContext());

  VkResult result = vkMapMemory(vk_device->getHandle(),
                                vk_device_memory_,
                                0,
                                vk_memory_requirements_.size,
                                0,
                                data);
  CHECK_VKRESULT(result, "mapping buffer");
  is_mapped_ = true;
}

void VulkanBaseBuffer::unmap() {
  CHECK(is_mapped_);
  const VulkanDeviceContext* vk_device =
      static_cast<const VulkanDeviceContext*>(&getDeviceContext());
  vkUnmapMemory(vk_device->getHandle(), vk_device_memory_);
  is_mapped_ = false;
}

}  // namespace gfx
