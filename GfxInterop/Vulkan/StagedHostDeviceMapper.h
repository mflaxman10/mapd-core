#pragma once

#include "GfxDriver/Drivers/Vulkan/Commands/StagingContext.h"
#include "GfxInterop/InteropMapper.h"

namespace gfx {

class StagedHostDeviceMapper : public InteropMapper {
 public:
  explicit StagedHostDeviceMapper(BufferWrapperUqPtr&& source_buffer);
  StagedHostDeviceMapper() = delete;
  ~StagedHostDeviceMapper() override = default;

  static void modifySourceBufferCreateInfo(BufferCreateInfo& create_info) {
    create_info.usage |= BufferUsageBits::kTransferDestBit;
    create_info.access_type = BufferAccessType::kDeviceLocal;
  }

 private:
  StagingContext& staging_context_;
  void* staging_data_;

  InteropMappedBufferDescriptor mapImpl() override;
  void unmapImpl() noexcept override;
};

}  // namespace gfx
