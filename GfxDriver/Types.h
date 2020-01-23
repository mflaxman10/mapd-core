#pragma once

#include <limits>
#include <memory>
#include <vector>

#include "GfxDriver/Enums.h"

namespace GfxDriver {

using CStrVector = std::vector<const char*>;

struct BaseTypeGLSL;
using TypeGLSLUqPtr = std::unique_ptr<BaseTypeGLSL>;
using TypeGLSLShPtr = std::shared_ptr<BaseTypeGLSL>;

class DriverInstance;
using DriverInstanceUqPtr = std::unique_ptr<DriverInstance>;

class BaseDriver;
using BaseDriverUqPtr = std::unique_ptr<BaseDriver>;

/** Device handle. This should be used to identify a logical device
 *  and treated as an opaque type. Currently it is enforced that this
 *  matches the Cuda ID for the device when using Cuda for queries **/
using DeviceId = uint32_t;
constexpr DeviceId NullDeviceId = std::numeric_limits<DeviceId>::max();

/** Logical device and associated data structures configured for rendering.
 *  Usually a single physical device but may be multiple devices depending
 *  on which driver is selected.
 *  For OpenGL this is effectively a wrapper around the OpenGL context. For
 *  Vulkan this wraps the VkDevice object, the active Queues, StagingContext,
 *  and CommandContexts **/
class DeviceContext;
using DeviceContextUqPtr = std::unique_ptr<DeviceContext>;

// Abstract primitive assemblies
// VAO on GL
// VertexInputState and InputAssemblyState on Vulkan
class PrimitiveAssembly;
using PrimitiveAssemblyUqPtr = std::unique_ptr<PrimitiveAssembly>;

// Abstract material
class Material;
using MaterialUqPtr = std::unique_ptr<Material>;

// API-agnostic base class for graphics resources (buffers, shaders, textures etc.)
class Resource;
using ResourceUqPtr = std::unique_ptr<Resource>;

// resource interface classes
class Texture2d;
class Texture2dArray;
class Framebuffer;
class Buffer;
class Shader;

// resource wrapper classes
class BufferWrapper;

// other shared classes
class AttachmentManager;
class LayoutBuffer;
class UniformBuffer;
class ShaderStorageBuffer;
class IndirectDrawVertexBuffer;
class IndirectDrawIndexBuffer;
class IndexBuffer;
class VertexBuffer;

// layouts
class BaseBufferLayout;
class InterleavedBufferLayout;
class SequentialBufferLayout;
class ShaderBlockLayout;
using BufferLayoutShPtr = std::shared_ptr<BaseBufferLayout>;
using InterleavedBufferLayoutShPtr = std::shared_ptr<InterleavedBufferLayout>;
using SequentialBufferLayoutShPtr = std::shared_ptr<SequentialBufferLayout>;
using ShaderBlockLayoutShPtr = std::shared_ptr<ShaderBlockLayout>;

// API-agnostic resource API handle type (OpenGL 'name' or Vulkan VkHandle)
using ResourceHandle = uint32_t;  // uint64_t later

// Internal per-context IDs and Device/ID pairs
using ResourceId = uint32_t;
using UniqueResourceId = std::pair<DeviceId, ResourceId>;

// Data captured at resource creation for tracking purposes
struct ResourceTrackingData {
  std::string origin;
  std::string stackTrace;
};

// Per-context
class ResourceManager;
using ResourceManagerUqPtr = std::unique_ptr<ResourceManager>;

struct TextureSamplerState {
  SamplerFilterMode minFilterMode;
  SamplerFilterMode magFilterMode;
  SamplerWrapMode wrapModeS;
  SamplerWrapMode wrapModeT;
  // SamplerMipmapMode
  // Anisotropy

  TextureSamplerState();
  TextureSamplerState(const SamplerFilterMode minFilterMode,
                      const SamplerFilterMode magFilterMode,
                      const SamplerWrapMode wrapModeS,
                      const SamplerWrapMode wrapModeT);

  bool operator==(const TextureSamplerState& rhs) const;
  bool operator!=(const TextureSamplerState& rhs) const;
};

/*
 * buffer attribute templated type explicit instantiations
 */

template <BufferAttrType dataType>
struct BufferAttrTypeSelector {
  using type = void;
  static const int num_components = 1;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kUint> {
  using type = unsigned int;
  static const int num_components = 1;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kVec2ui> {
  using type = unsigned int;
  static const int num_components = 2;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kVec3ui> {
  using type = unsigned int;
  static const int num_components = 3;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kVec4ui> {
  using type = unsigned int;
  static const int num_components = 4;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kInt> {
  using type = int;
  static const int num_components = 1;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kVec2i> {
  using type = int;
  static const int num_components = 2;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kVec3i> {
  using type = int;
  static const int num_components = 3;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kVec4i> {
  using type = int;
  static const int num_components = 4;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kFloat> {
  using type = float;
  static const int num_components = 1;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kVec2f> {
  using type = float;
  static const int num_components = 2;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kVec3f> {
  using type = float;
  static const int num_components = 3;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kVec4f> {
  using type = float;
  static const int num_components = 4;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kDouble> {
  using type = double;
  static const int num_components = 1;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kVec2d> {
  using type = double;
  static const int num_components = 2;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kVec3d> {
  using type = double;
  static const int num_components = 3;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kVec4d> {
  using type = double;
  static const int num_components = 4;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kUint64> {
  using type = uint64_t;
  static const int num_components = 1;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kVec2ui64> {
  using type = uint64_t;
  static const int num_components = 2;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kVec3ui64> {
  using type = uint64_t;
  static const int num_components = 3;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kVec4ui64> {
  using type = uint64_t;
  static const int num_components = 4;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kInt64> {
  using type = int64_t;
  static const int num_components = 1;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kVec2i64> {
  using type = int64_t;
  static const int num_components = 2;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kVec3i64> {
  using type = int64_t;
  static const int num_components = 3;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kVec4i64> {
  using type = int64_t;
  static const int num_components = 4;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kMat3x2f> {
  using type = float;
  static const int num_components = 6;
};
template <>
struct BufferAttrTypeSelector<BufferAttrType::kMat3x2d> {
  using type = double;
  static const int num_components = 6;
};

/*
 * conversions to string
 */

std::string to_string(const UniqueResourceId& id);

}  // namespace GfxDriver

/*
 * streaming
 */

std::ostream& operator<<(std::ostream& os, const GfxDriver::UniqueResourceId& value);
