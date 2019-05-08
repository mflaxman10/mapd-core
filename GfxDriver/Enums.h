#ifndef GFXDRIVER_ENUMS_H
#define GFXDRIVER_ENUMS_H

#include <cstdint>
#include <string>

namespace GfxDriver {

/** Driver API in use **/
enum class DriverType : uint8_t { OpenGL, Vulkan };

/**
 * Optional capability flags that can be retrieved via queryCapability. These
 * allow checking for features that we will take advantage of if available like
 * 64-bit vertex attributes and pipeline statistics, along with in-development
 * features such as Spir-V support. If an optional feature becomes mandatory, the
 * flag will be deprecated and later removed.
 **/
enum class DriverCapability : uint8_t {
  NoError,
  SpirV,
  PipelineStats,
  ShaderAtomicCounter,
  ExternalMemoryObject,
  ExternalSemaphore
};

/**
 * Abstraction of pixel formats
 **/
enum class PixelFormat : uint8_t {
  R8,
  RG8,
  RGB8,
  RGBA8,
  R32UI,
  R32I,
  Depth24,
  Depth32F,
  Depth24Stencil8,
  Depth32FStencil8
};

/**
 * Abstraction of buffer usage flags
 **/

enum class BufferUsageFlags : uint8_t { Static = 1 << 0, Dynamic = 1 << 1 };

/**
 * conversions to string
 **/

std::string to_string(const PixelFormat value);

/**
 * streaming
 **/

}  // namespace GfxDriver

std::ostream& operator<<(std::ostream& os, const GfxDriver::PixelFormat value);

#endif  // GFXDRIVER_ENUMS_H
