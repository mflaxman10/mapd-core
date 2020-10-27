#pragma once

#include "GfxDriver/Drivers/Vulkan/Commands/StagingContext.h"
#include "GfxInterop/InteropMapper/InteropMapper.h"

namespace gfx {

class StagedHostDeviceMapper : public InteropMapper {
 public:
  explicit StagedHostDeviceMapper(resource_ptr<BufferWrapper>&& source_buffer);
  StagedHostDeviceMapper() = delete;
  ~StagedHostDeviceMapper() override = default;

  static void modifySourceBufferCreateInfo(BufferCreateInfo& create_info) {
    create_info.usage |= BufferUsageBits::kTransferDestBit;
    create_info.access_type = BufferAccessType::kDeviceLocal;
    create_info.access_freq = BufferAccessFreq::kDynamic;
  }

 private:
  StagingContext& staging_context_;
  VulkanBaseBuffer* staging_buffer_;

  InteropMappedBufferDescriptor mapImpl() override;
  void unmapImpl() noexcept override;
};

}  // namespace gfx
