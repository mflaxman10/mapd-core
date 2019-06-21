#ifndef GFXDRIVER_RESOURCE_H_
#define GFXDRIVER_RESOURCE_H_

#include <GfxDriver/Enums.h>
#include <GfxDriver/RenderError.h>
#include <GfxDriver/Types.h>
#include "Shared/Logger.h"

#include <glbinding/gl/types.h>

namespace GfxDriver {

namespace GL {
class GLResourceManager;
}

class Resource {
 public:
  Resource() = delete;
  explicit Resource(const DeviceContext& deviceCtx, ResourceType type);
  virtual ~Resource() = default;

  const DeviceContext& getDeviceContext() const;
  ResourceType getResourceType() const;
  UniqueResourceId getUniqueResourceId() const;

  virtual ResourceHandle getResourceHandle() const = 0;

  bool isUsable() const;
  void isUsable(const char* filename, int lineno) const;
  bool isUsableOnThread() const;
  void validateUsability(const char* filename, int lineno, bool checkThread = true) const;

  const ResourceTrackingData& getTrackingData() const;

  void cleanupResource();

 protected:
  void _setUsable();
  void _setUnusable();
  void _setResourceId(const ResourceId resourceId);
  void _setTrackingData(ResourceTrackingData trackingData);

 private:
  virtual void _cleanupResource() = 0;
  virtual void _makeEmpty() = 0;

  const DeviceContext& _deviceCtx;
  ResourceType _resourceType;
  ResourceId _resourceId;
  bool _usable;
  ResourceTrackingData _trackingData;

  friend class GfxDriver::GL::GLResourceManager;
};

}  // namespace GfxDriver

#endif  // GFXDRIVER_RESOURCES_H_
