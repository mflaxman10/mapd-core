#pragma once

#include <cstdint>
#include <string>

namespace gfx {

/**
 * Driver API in use
 **/

enum class DriverType { kOpenGL, kVulkan };
constexpr int32_t kNumDriverTypes = 2;

enum class DeviceVendor { kNvidia, kAMD, kIntel, kOther };

/**
 * Optional capability flags that can be retrieved via queryCapability. These
 * allow checking for features that we will take advantage of if available like
 * 64-bit vertex attributes and pipeline statistics, along with in-development
 * features such as Spir-V support. If an optional feature becomes mandatory, the
 * flag will be deprecated and later removed.
 **/

enum class DriverCapability {
  kNoError,
  kSpirV,
  kDeviceUUID,
  kPipelineStats,
  kShaderAtomicCounter,
  kExternalMemoryObject,
  kExternalSemaphore
};

}  // namespace gfx
