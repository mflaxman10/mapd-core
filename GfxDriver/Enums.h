#pragma once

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

enum class DriverCapability {
  kNoError,
  kSpirV,
  kDeviceUUID,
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
  kPixelBuffer,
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

enum class SamplerFilterMode : uint8_t { kNearest, kLinear };

enum class SamplerMipmapMode : uint8_t { kNearest, kLinear };

enum class SamplerWrapMode : uint8_t {
  kRepeat,
  kMirrorRepeat,
  kClampEdge,
  kClampBorder,
  kCOUNT
};

/**
 * Buffers and Buffer Attributes
 **/

enum class BufferType : uint8_t {
  kVertexBuffer,
  kPixelBuffer,
  kUniformBuffer,
  kIndexBuffer,
  kIndirectDrawVertexBuffer,
  kIndirectDrawIndexBuffer,
  kShaderStorageBuffer,
  kCOUNT
};

enum class BufferAttrType : uint8_t {
  kUint,
  kVec2ui,
  kVec3ui,
  kVec4ui,

  kInt,
  kVec2i,
  kVec3i,
  kVec4i,

  kFloat,
  kVec2f,
  kVec3f,
  kVec4f,

  kDouble,
  kVec2d,
  kVec3d,
  kVec4d,

  kUint64,
  kVec2ui64,
  kVec3ui64,
  kVec4ui64,

  kInt64,
  kVec2i64,
  kVec3i64,
  kVec4i64,

  kMat3x2f,
  kMat3x2d,

  kCOUNT
};

enum class BufferLayoutType : uint8_t { kInterleaved, kSequential, kCustom };

// see: https://www.opengl.org/wiki/Interface_Block_(GLSL)#Memory_layout
// for a description of the different layout types
enum class ShaderBlockLayoutType : uint8_t { kStd140, kStd430 };

// Storage qualifiers for interface blocks: see
// https://www.opengl.org/wiki/Interface_Block_(GLSL)#Syntax
enum class ShaderBlockStorageQualifierType : uint8_t { kUniform, kBuffer };

// index buffer data type
enum class IndexBufferDataType { kUnsignedShort, kUnsignedInt };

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
std::string to_string(const BufferLayoutType value);
std::string to_string_glsl_decl(const BufferAttrType value);
std::string to_string_gl_enum(const BufferAttrType value);
std::string to_string(const ShaderBlockLayoutType value);
std::string to_string(const ShaderBlockStorageQualifierType value);
std::string to_string(const IndexBufferDataType value);
std::string to_string(const BufferType value);

/**
 * other useful helpers for enums
 **/

uint32_t pixelFormatDataSize(const PixelFormat pixelFormat);
BufferAttrType getFltEquivType(const BufferAttrType intype);

/**
 * streaming
 **/

std::ostream& operator<<(std::ostream& os, const ResourceType value);
std::ostream& operator<<(std::ostream& os, const PixelFormat value);
std::ostream& operator<<(std::ostream& os, const BufferAccessType value);
std::ostream& operator<<(std::ostream& os, const BufferAccessFreq value);
std::ostream& operator<<(std::ostream& os, const SamplerFilterMode value);
std::ostream& operator<<(std::ostream& os, const SamplerMipmapMode value);
std::ostream& operator<<(std::ostream& os, const SamplerWrapMode value);
std::ostream& operator<<(std::ostream& os, const BufferLayoutType value);
std::ostream& operator<<(std::ostream& os, const BufferAttrType value);
std::ostream& operator<<(std::ostream& os, const ShaderBlockLayoutType value);
std::ostream& operator<<(std::ostream& os, const ShaderBlockStorageQualifierType value);
std::ostream& operator<<(std::ostream& os, const IndexBufferDataType value);
std::ostream& operator<<(std::ostream& os, const BufferType value);

}  // namespace GfxDriver
