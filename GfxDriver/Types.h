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

}  // namespace GfxDriver

#endif  // GFXDRIVER_TYPES_H
