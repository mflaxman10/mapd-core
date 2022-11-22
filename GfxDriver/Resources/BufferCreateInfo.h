#pragma once

#include "GfxDriver/Resources/Enums.h"

namespace gfx {

struct BufferCreateInfo {
  BufferType buffer_type = BufferType::kUnspecified;
  uint64_t size = 0;
  BufferUsageBits usage = BufferUsageBits::kNone;
  BufferAccessType access_type = BufferAccessType::kDeviceLocal;
  BufferAccessFreq access_freq = BufferAccessFreq::kDynamic;
  int32_t import_allocation_fd = -1;
};

}  // namespace gfx
