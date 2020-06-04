#pragma once

#include <vulkan/vulkan.h>

#include "GfxDriver/Resources/Buffer.h"

namespace gfx {

VkFlags buffer_type_to_memory_properties_bits(BufferType buffer_type);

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
  void map(void** data);
  void unmap();

  uint64_t num_bytes_;
  VkDeviceMemory vk_device_memory_;
  VkMemoryRequirements vk_memory_requirements_;
  // TODO(scb): replace is_mappable_ with BufferAccessType once that
  // is properly set everywhere
  bool is_mappable_;
  bool is_mapped_;
};

}  // namespace gfx
