#include "GfxDriver/Resources/Resource.h"

#include "GfxDriver/DeviceContext.h"

namespace GfxDriver {

Resource::Resource(const DeviceContext& device_ctx, ResourceType resource_type)
    : device_ctx_(device_ctx)
    , resource_type_(resource_type)
    , resource_id_(0)
    , usable_(false) {}

const DeviceContext& Resource::getDeviceContext() const {
  return device_ctx_;
}

ResourceType Resource::getResourceType() const {
  return resource_type_;
}

UniqueResourceId Resource::getUniqueResourceId() const {
  return {device_ctx_.getGpuId(), resource_id_};
}

bool Resource::isUsable() const {
  return usable_;
}

void Resource::isUsable(const char* filename, int lineno) const {
  RUNTIME_EX_ASSERT(
      usable_ == true,
      std::string(filename) + ":" + std::to_string(lineno) + " The resource of type " +
          to_string(getResourceType()) +
          " is not usable. Cannot use resource. This could be a result of the "
          "resource being uninitialized, an error occurred during initialization, or the "
          "resource was "
          "cleaned up or flagged unusable by an outside source.");
}

bool Resource::isUsableOnThread() const {
  return (isUsable() && device_ctx_.isActiveOnCurrentThread());
}

void Resource::validateUsability(const char* filename,
                                 int lineno,
                                 bool check_thread) const {
  isUsable(filename, lineno);
}

const ResourceTrackingData& Resource::getTrackingData() const {
  return tracking_data_;
}

void Resource::cleanupResource() {
  if (isUsableOnThread()) {
    cleanupResourceBase();
  } else if (isUsable()) {
    // TODO(croot): do we automatically put the context on the current thread
    // to do a proper cleanup?
    THROW_RUNTIME_EX(
        "Trying to clean up resource, but DeviceContext isn't activated on the current "
        "thread.");
  } else {
    makeEmpty();
  }
  setUnusable();
}

void Resource::setUsable() {
  usable_ = true;
}

void Resource::setUnusable() {
  usable_ = false;
}

void Resource::setResourceId(const ResourceId resource_id) {
  resource_id_ = resource_id;
}

void Resource::setTrackingData(ResourceTrackingData tracking_data) {
  tracking_data_ = std::move(tracking_data);
}

}  // namespace GfxDriver