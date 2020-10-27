#pragma once

#include "GfxInterop/InteropMapper/InteropMapper.h"

namespace gfx {

class UnstagedHostDeviceMapper : public InteropMapper {
 public:
  explicit UnstagedHostDeviceMapper(resource_ptr<BufferWrapper>&& source_buffer,
                                    ResourceManager& resource_mgr);
  UnstagedHostDeviceMapper() = delete;
  ~UnstagedHostDeviceMapper() override = default;

  static constexpr void modifySourceBufferCreateInfo(BufferCreateInfo& create_info) {
    create_info.access_type = BufferAccessType::kHostVisible;
    create_info.access_freq = BufferAccessFreq::kDynamic;
  }

  const BufferWrapper& getSourceBuffer() const override;

 private:
  ResourceManager& resource_mgr_;
  resource_ptr<HostVisibleBufferWrapper> host_visible_source_buffer_;

  InteropMappedBufferDescriptor mapImpl() override;
  void unmapImpl() noexcept override;
};

}  // namespace gfx
