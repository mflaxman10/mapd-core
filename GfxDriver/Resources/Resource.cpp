#include <GfxDriver/DeviceContext.h>
#include <GfxDriver/Resources/Resource.h>

namespace GfxDriver {

Resource::Resource(const DeviceContext& deviceCtx, ResourceType rsrcType)
    : _deviceCtx(deviceCtx), _resourceType(rsrcType), _resourceId(0), _usable(false) {}

const DeviceContext& Resource::getDeviceContext() const {
  return _deviceCtx;
}

ResourceType Resource::getResourceType() const {
  return _resourceType;
}

UniqueResourceId Resource::getUniqueResourceId() const {
  return {_deviceCtx.getGpuId(), _resourceId};
}

bool Resource::isUsable() const {
  return _usable;
}

void Resource::isUsable(const char* filename, int lineno) const {
  RUNTIME_EX_ASSERT(
      _usable == true,
      std::string(filename) + ":" + std::to_string(lineno) + " The resource of type " +
          to_string(getResourceType()) +
          " is not usable. Cannot use resource. This could be a result of the "
          "resource being uninitialized, an error occurred during initialization, or the "
          "resource was "
          "cleaned up or flagged unusable by an outside source.");
}

bool Resource::isUsableOnThread() const {
  return (isUsable() && _deviceCtx.isActiveOnCurrentThread());
}

void Resource::validateUsability(const char* filename,
                                 int lineno,
                                 bool checkThread) const {
  isUsable(filename, lineno);
}

const ResourceTrackingData& Resource::getTrackingData() const {
  return _trackingData;
}

void Resource::cleanupResource() {
  if (isUsableOnThread()) {
    _cleanupResource();
  } else if (isUsable()) {
    // TODO(croot): do we automatically put the context on the current thread
    // to do a proper cleanup?
    THROW_RUNTIME_EX(
        "Trying to clean up resource, but DeviceContext isn't activated on the current "
        "thread.");
  } else {
    _makeEmpty();
  }
  _setUnusable();
}

void Resource::_setUsable() {
  _usable = true;
}

void Resource::_setUnusable() {
  _usable = false;
}

void Resource::_setResourceId(const ResourceId resourceId) {
  _resourceId = resourceId;
}

void Resource::_setTrackingData(ResourceTrackingData trackingData) {
  _trackingData = std::move(trackingData);
}

}  // namespace GfxDriver