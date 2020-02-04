#pragma once

#include <glbinding/gl/types.h>

#include "GfxDriver/RenderError.h"
#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/Types.h"
#include "Shared/Logger.h"

namespace GfxDriver {

namespace GL {
class GLResourceManager;
}

class Resource {
 public:
  Resource() = delete;
  explicit Resource(const DeviceContext& device_ctx, ResourceType type);
  virtual ~Resource() = default;

  const DeviceContext& getDeviceContext() const;
  ResourceType getResourceType() const;
  UniqueResourceId getUniqueResourceId() const;

  virtual ResourceHandle getResourceHandle() const = 0;

  bool isUsable() const;
  void isUsable(const char* filename, int lineno) const;
  bool isUsableOnThread() const;
  void validateUsability(const char* filename,
                         int lineno,
                         bool check_thread = true) const;

  const ResourceTrackingData& getTrackingData() const;

  void cleanupResource();

 protected:
  void setUsable();
  void setUnusable();
  void setResourceId(const ResourceId resource_id);
  void setTrackingData(ResourceTrackingData tracking_data);

 private:
  virtual void cleanupResourceBase() = 0;
  virtual void makeEmpty() = 0;

  const DeviceContext& device_ctx_;
  ResourceType resource_type_;
  ResourceId resource_id_;
  bool usable_;
  ResourceTrackingData tracking_data_;

  friend class GfxDriver::GL::GLResourceManager;

  // so BufferWrapper can call makeEmpty()
  // @TODO(se) fix it
  friend class BufferWrapper;
};

}  // namespace GfxDriver
