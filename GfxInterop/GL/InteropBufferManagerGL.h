#pragma once

#include "GfxInterop/InteropBufferManager.h"

namespace gfx {
class InteropBufferManagerGL : public InteropBufferManager {
 public:
  InteropBufferManagerGL(DeviceContext& deviceCtx);

 private:
  std::unique_ptr<InteropMapper> createInteropMappableBufferImpl(
      std::string_view resource_tracking_string,
      const InteropBufferCreateInfo& create_info,
      const DeviceContext& device_ctx) override;
};
}  // namespace gfx
