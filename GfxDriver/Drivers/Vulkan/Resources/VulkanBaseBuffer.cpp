#include "GfxDriver/Drivers/Vulkan/Resources/VulkanBaseBuffer.h"

#include "GfxDriver/Drivers/Vulkan/Commands/StagingContext.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanHostVisibleBufferWrapper.h"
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

bool buffer_access_type_to_enable_export(BufferAccessType access_type) {
  switch (access_type) {
    case BufferAccessType::kHostVisible:
    case BufferAccessType::kDeviceLocal:
      return false;
    case BufferAccessType::kExternalApi:
      return true;
  }
  UNREACHABLE();
  return false;
}

}  // namespace

VkFlags buffer_access_type_to_memory_properties_bits(BufferAccessType access_type) {
  switch (access_type) {
    case BufferAccessType::kDeviceLocal:
    case BufferAccessType::kExternalApi:
      return VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    case BufferAccessType::kHostVisible:
      return VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
  }
  UNREACHABLE();
  return VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
}

VulkanBaseBuffer::VulkanBaseBuffer(const DeviceContext& device_ctx,
                                   BufferType type,
                                   BufferAccessType access_type,
                                   BufferAccessFreq access_freq)
    : Buffer(device_ctx, type, access_type, access_freq)
    , num_bytes_{0}
    , vk_device_memory_{VK_NULL_HANDLE}
    , vk_memory_requirements_({}) {}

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

  const auto access_type = getAccessType();

  // create info
  VkBufferCreateInfo buffer_info = {};
  buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  buffer_info.size = num_bytes;
  // TODO(scb): usage flags should be taken directly from BufferAccessType
  buffer_info.usage = buffer_type_to_usage_bits(getType());
  buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

  VkExternalMemoryBufferCreateInfo external_memory_buffer_ci = {};
  bool enable_export = buffer_access_type_to_enable_export(access_type);
  if (enable_export) {
    // chain struct for external memory config
    external_memory_buffer_ci.sType =
        VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO;
    external_memory_buffer_ci.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
    buffer_info.pNext = &external_memory_buffer_ci;
  }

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
  result = vk_device.getMemoryManager().alloc(
      vk_memory_requirements_,
      buffer_access_type_to_memory_properties_bits(access_type),
      enable_export,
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
  if (isMappable()) {
    VulkanHostVisibleBufferWrapper::mapImpl(*this, &buffer_data);
  } else {
    staging_buffer = static_cast<VulkanBaseBuffer*>(
        vk_device.getStagingContext().acquireStagingBuffer(num_bytes));
    CHECK(staging_buffer);
    VulkanHostVisibleBufferWrapper::mapImpl(*staging_buffer, &buffer_data);
  }
  CHECK(buffer_data);

  ScopeGuard cleanup_mapping = [&] {
    // unmap buffer
    if (isMappable()) {
      VulkanHostVisibleBufferWrapper::unmapImpl(*this);
    } else {
      vk_device.getStagingContext().releaseStagingBuffer(this);
    }
  };

  // copy data
  void* buffer_sub_data = (void*)((unsigned char*)buffer_data + byte_offset);
  memcpy(buffer_sub_data, data, num_bytes);
}

}  // namespace gfx
