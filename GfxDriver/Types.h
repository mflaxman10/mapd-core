#ifndef GFXDRIVER_TYPES_H
#define GFXDRIVER_TYPES_H

#include <memory>

#include "Enums.h"

namespace GfxDriver {

class DriverInstance;
using DriverInstanceUqPtr = std::unique_ptr<DriverInstance>;

class BaseDriver;
using BaseDriverUqPtr = std::unique_ptr<BaseDriver>;

/** Device handle. This should be used to identify a logical device
 *  and treated as an opaque type. Currently it is enforced that this
 *  matches the Cuda ID for the device when using Cuda for queries **/
using DeviceId = uint32_t;

/** Logical device and associated data structures configured for rendering.
 *  Usually a single physical device but may be multiple devices depending
 *  on which driver is selected.
 *  For OpenGL this is effectively a wrapper around the OpenGL context. For
 *  Vulkan this wraps the VkDevice object, the active Queues, StagingContext,
 *  and CommandContexts **/
class DeviceContext;
using DeviceContextShPtr = std::shared_ptr<DeviceContext>;
using DeviceContextUqPtr = std::unique_ptr<DeviceContext>;
using DeviceContextWkPtr = std::weak_ptr<DeviceContext>;

// API-agnostic base class for graphics resources (buffers, shaders, textures etc.)
class Resource;
using ResourceShPtr = std::shared_ptr<Resource>;
using ResourceUqPtr = std::unique_ptr<Resource>;
using ResourceWkPtr = std::weak_ptr<Resource>;

// resource interface classes
class Texture2d;
class Texture2dArray;
class Framebuffer;

// other shared classes
class AttachmentManager;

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

std::string to_string(const UniqueResourceId& id);

}  // namespace GfxDriver

std::ostream& operator<<(std::ostream& os, const GfxDriver::UniqueResourceId& value);

#endif  // GFXDRIVER_TYPES_H
