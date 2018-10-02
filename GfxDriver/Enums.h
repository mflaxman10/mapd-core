#ifndef GFXDRIVER_ENUMS_H
#define GFXDRIVER_ENUMS_H

#include <cstdint>

namespace GfxDriver {

/** Driver API in use **/
enum class DriverType : uint8_t { OpenGL, Vulkan };

/**
 * Optional capability flags that can be retrieved via queryCapability. These
 * allow checking for features that we will take advantage of if available like
 * 64-bit vertex attributes and pipeline statistics, along with in-development
 * features such as Spir-V support. If an optional feature becomes mandatory, the
 * flag will be deprecated and later removed.
 * */
enum class DriverCapability : uint8_t {
  Int64VertexAttribs,
  NoError,
  SpirV,
  PipelineStats,
  ShaderAtomicCounter,
  ExternalMemoryObject,
  ExternalSemaphore
};

}  // namespace GfxDriver

#endif  // GFXDRIVER_ENUMS_H
