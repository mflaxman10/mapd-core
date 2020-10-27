#pragma once

#include "GfxDriver/DeviceContext.h"
#include "GfxInterop/InteropMapper/InteropMapper.h"

namespace gfx {

/**
 * Used as a dummy hack mapper that will lazily throw a check when the client attempts to
 * map instead of at creation. This may be acceptible for interim states when interops are
 * not yet supported but are being worked on, allowing clients some flexibility. It is
 * however more ideal for this never to be used and for it to be removed.
 */
class UnsupportedMapperImpl : public InteropMapper {
 public:
  explicit UnsupportedMapperImpl(resource_ptr<BufferWrapper>&& source_buffer)
      : InteropMapper(std::move(source_buffer)) {}
  UnsupportedMapperImpl() = delete;
  ~UnsupportedMapperImpl() override = default;

  static constexpr void modifySourceBufferCreateInfo(BufferCreateInfo& create_info) {
    create_info.access_type = BufferAccessType::kDeviceLocal;
    create_info.access_freq = BufferAccessFreq::kDynamic;
  }

 private:
  InteropMappedBufferDescriptor mapImpl() override {
    auto const& device_ctx = getSourceBuffer().getDeviceContext();
    CHECK(false) << "vendor:driver (" << static_cast<int>(device_ctx.getVendor()) << ":"
                 << static_cast<int>(device_ctx.getDriverType()) << " not supported";
    return {nullptr, 0};
  }

  void unmapImpl() noexcept override {
    auto const& device_ctx = getSourceBuffer().getDeviceContext();
    CHECK(false) << "vendor:driver (" << static_cast<int>(device_ctx.getVendor()) << ":"
                 << static_cast<int>(device_ctx.getDriverType()) << " not supported";
  }
};

}  // namespace gfx
