#pragma once

#include <cstdint>
#include <ostream>
#include <string>

#include "Shared/EnumBitmaskOps.h"

namespace gfx {

/**
 * Driver API in use
 **/

enum class DriverType { kOpenGL, kVulkan };
constexpr int32_t kNumDriverTypes = 2;

enum class GfxUsage {
  kCudaInterop,
  kSingleGpuPreferDiscreet,
  kSingleGpuPreferIntegrated,
  kCpuEmulation
};

enum class DeviceVendor { kNvidia, kAMD, kIntel, kMesa, kOther };

enum class DeviceType { kDiscreetGpu, kIntegratedGpu, kVirtualGpu, kCPU, kOther };

std::ostream& operator<<(std::ostream& os, const GfxUsage& usage);
std::ostream& operator<<(std::ostream& os, const DeviceVendor& vendor);
std::ostream& operator<<(std::ostream& os, const DeviceType& type);

/**
 * Optional capability flags that can be retrieved via queryCapability. These
 * allow checking for features that we will take advantage of if available like
 * 64-bit vertex attributes and pipeline statistics, along with in-development
 * features such as Spir-V support. If an optional feature becomes mandatory, the
 * flag will be deprecated and later removed.
 **/

enum class DriverCapability {
  kBufferMemoryExport,
  kImageMemoryExport,
  kSubgroupVote,
  kSubgroupBallot,
  kSubgroupArithmetic,
  kSubgroupExtendedTypes,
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
  kNone = 0,
  kBufferMemoryExport = 1 << 0,
  kImageMemoryExport = 1 << 1,
  kSemaphoreExport = 1 << 2,
  kMemoryBudget = 1 << 3,
  kSubgroupVote = 1 << 4,
  kSubgroupBallot = 1 << 5,
  kSubgroupArithmetic = 1 << 6,
  kSubgroupExtendedTypes = 1 << 7,
  kMeshShaders = 1 << 8,
  kTaskShaders = 1 << 9,  // nvidia driver ver < 460 crashes
  kAll = 0xFFFF
};

}  // namespace gfx

ENABLE_BITMASK_OPS(::gfx::DeviceCapabilityBits);
