#pragma once

#include <memory>

#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Types.h"

namespace gfx {

// API-agnostic base class for graphics resources (buffers, shaders, textures etc.)
class Resource;
using ResourceUqPtr = std::unique_ptr<Resource>;

// resource interface classes
class Texture2d;
class Texture2dArray;
class Framebuffer;
class Buffer;
class Shader;
class ImageView;
class ImageSampler;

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
using ResourceHandle = uint64_t;

// Internal per-context IDs and Device/ID pairs
using ResourceId = uint32_t;
using UniqueResourceId = std::pair<DeviceId, ResourceId>;

// Data captured at resource creation for tracking purposes
struct ResourceTrackingData {
  std::string origin;
  std::string stackTrace;
};

// Abstract primitive assemblies
// VAO on GL
// VertexInputState and InputAssemblyState on Vulkan
class PrimitiveAssembly;
using PrimitiveAssemblyUqPtr = std::unique_ptr<PrimitiveAssembly>;

// Abstract material
class Material;
using MaterialUqPtr = std::unique_ptr<Material>;

/*
 * conversions to string
 */

std::string to_string(const UniqueResourceId& id);

}  // namespace gfx

/*
 * streaming
 */

std::ostream& operator<<(std::ostream& os, const gfx::UniqueResourceId& value);
