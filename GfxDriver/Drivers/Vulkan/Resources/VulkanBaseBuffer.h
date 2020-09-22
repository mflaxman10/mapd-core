#pragma once

#include <vulkan/vulkan.h>

#include "GfxDriver/Resources/Buffer.h"

namespace gfx {

VkFlags buffer_access_type_to_memory_properties_bits(BufferAccessType access_type);

class VulkanBaseBuffer : public Buffer {
 public:
  explicit VulkanBaseBuffer(const DeviceContext& device_ctx,
                            BufferType buffer_type,
                            BufferAccessType access_type = BufferAccessType::kHostVisible,
                            BufferAccessFreq access_freq = BufferAccessFreq::kStatic);
  explicit VulkanBaseBuffer(const DeviceContext& device_ctx,
                            BufferType buffer_type,
                            uint64_t num_bytes,
                            BufferAccessType access_type = BufferAccessType::kHostVisible,
                            BufferAccessFreq access_freq = BufferAccessFreq::kStatic);
  ~VulkanBaseBuffer() override;

  virtual uint64_t getNumBytes() const override { return num_bytes_; }

  virtual void create(const void* data, uint64_t num_bytes) override;
  virtual void rebuild(const void* data, uint64_t num_bytes) override;

  // Dynamic buffers only
  virtual void updateSubData(const void* data,
                             uint64_t num_bytes,
                             uint64_t byte_offset) override;

 protected:
  void cleanupResourceBase() override;
  void makeEmpty() override;

 private:
  uint64_t num_bytes_;
  VkDeviceMemory vk_device_memory_;
  VkMemoryRequirements vk_memory_requirements_;

  friend class VulkanHostVisibleBufferWrapper;
  friend struct VulkanBaseBufferInternalsAccessor;
};

}  // namespace gfx
