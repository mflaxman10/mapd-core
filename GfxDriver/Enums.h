#ifndef GFXDRIVER_ENUMS_H
#define GFXDRIVER_ENUMS_H

#include <cstdint>
#include <string>

namespace GfxDriver {

/**
 * Driver API in use
 **/

enum class DriverType : uint8_t { kOpenGL, kVulkan };

/**
 * Optional capability flags that can be retrieved via queryCapability. These
 * allow checking for features that we will take advantage of if available like
 * 64-bit vertex attributes and pipeline statistics, along with in-development
 * features such as Spir-V support. If an optional feature becomes mandatory, the
 * flag will be deprecated and later removed.
 **/

enum class DriverCapability : uint8_t {
  kNoError,
  kSpirV,
  kPipelineStats,
  kShaderAtomicCounter,
  kExternalMemoryObject,
  kExternalSemaphore
};

/**
 * Resource Types
 **/

enum class ResourceType : uint8_t {
  kShader,
  kFramebuffer,
  kTexture2d,
  kTexture2dArray,
  kVertexBuffer,
  kIndexBuffer,
  kUniformBuffer,
  kPixelBuffer2d,
  kIndirectDrawVertexBuffer,
  kIndirectDrawIndexBuffer,
  kVertexArray,
  kShaderStorageBuffer
};

/**
 * Pixel formats
 * Used for all image-related objects (textures, framebuffers, PBOs)
 **/

enum class PixelFormat : uint8_t {
  kR8,
  kRG8,
  kRGB8,
  kRGBA8,
  kR32UI,
  kR32I,
  kDepth24,
  kDepth32F,
  kDepth24Stencil8,
  kDepth32FStencil8,
  kCOUNT
};

/**
 * Buffer access controls
 **/

enum class BufferAccessType : uint8_t { kHostVisible, kDeviceLocal };

enum class BufferAccessFreq : uint8_t { kStatic, kDynamic };

/**
 * Texture Sampler controls
 **/

enum class SamplerFilterMode { kNearest, kLinear };

enum class SamplerMipmapMode { kNearest, kLinear };

enum class SamplerWrapMode { kRepeat, kMirrorRepeat, kClampEdge, kClampBorder, kCOUNT };

/**
 * conversions to string
 **/

std::string to_string(const ResourceType value);
std::string to_string(const PixelFormat value);
std::string to_string(const BufferAccessType value);
std::string to_string(const BufferAccessFreq value);
std::string to_string(const SamplerFilterMode value);
std::string to_string(const SamplerMipmapMode value);
std::string to_string(const SamplerWrapMode value);

/**
 * other useful helpers for enums
 **/

uint32_t pixelFormatDataSize(const PixelFormat pixelFormat);

}  // namespace GfxDriver

/**
 * streaming
 **/

std::ostream& operator<<(std::ostream& os, const GfxDriver::ResourceType value);
std::ostream& operator<<(std::ostream& os, const GfxDriver::PixelFormat value);
std::ostream& operator<<(std::ostream& os, const GfxDriver::BufferAccessType value);
std::ostream& operator<<(std::ostream& os, const GfxDriver::BufferAccessFreq value);
std::ostream& operator<<(std::ostream& os, const GfxDriver::SamplerFilterMode value);
std::ostream& operator<<(std::ostream& os, const GfxDriver::SamplerMipmapMode value);
std::ostream& operator<<(std::ostream& os, const GfxDriver::SamplerWrapMode value);

#endif  // GFXDRIVER_ENUMS_H
