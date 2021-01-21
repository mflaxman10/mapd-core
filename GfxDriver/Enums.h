#pragma once

#include <cstdint>
#include <string>

#include "Shared/EnumBitmaskOps.h"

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
  kMeshShaders,
  kTaskShaders  // nvidia driver ver < 460 crashes
};

/**
 * Bit flags for querying individual device capabilities
 * These are intended to simplify coalescing Vulkan device capabilities across
 * all devices in the system, and for querying individual devices in
 * experimental tests
 * */

enum class DeviceCapabilityBits : uint32_t {
  kNone = 0x0000,
  kMemoryBudget = 0x0001,
  kMeshShaders = 0x0002,
  kTaskShaders = 0x0004,  // nvidia driver ver < 460 crashes
  kAll = 0xFFFF
};

}  // namespace gfx

ENABLE_BITMASK_OPS(::gfx::DeviceCapabilityBits);
