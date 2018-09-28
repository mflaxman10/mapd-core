#include "GLResource.h"

#include "../GLResourceManager.h"
#include "../OpenGLContext.h"

namespace GfxDriver {
namespace GL {

GLResource::GLResource(const DeviceContextWkPtr& deviceCtxPtr, GLResourceType rsrcType)
    : _deviceCtxPtr(), _usable(false), _rsrcType(rsrcType) {
  CHECK(!deviceCtxPtr.expired());
  OpenGLContext* deviceCtx = dynamic_cast<OpenGLContext*>(deviceCtxPtr.lock().get());
  CHECK(deviceCtx != nullptr);
  _deviceCtxPtr = deviceCtxPtr;
}

UniqueResourceId GLResource::getRsrcId() const {
  RUNTIME_EX_ASSERT(
      !_deviceCtxPtr.expired(),
      "The renderer for the resource has been deleted. Cannot retrieve its unique id.");
  return std::make_pair(_deviceCtxPtr.lock()->getGpuId(), _rsrcId);
}

bool GLResource::isUsable() const {
  return (!_deviceCtxPtr.expired() && _usable);
}

bool GLResource::isUsableOnThread() const {
  return (isUsable() && !_deviceCtxPtr.expired() &&
          _deviceCtxPtr.lock()->isActiveOnCurrentThread());
}

OpenGLContext* GLResource::getOpenGLContext() {
  if (_deviceCtxPtr.expired()) {
    return nullptr;
  }
  return dynamic_cast<OpenGLContext*>(_deviceCtxPtr.lock().get());
}

OpenGLContextShPtr GLResource::getOpenGLContextShPtr_deprecated() {
  if (_deviceCtxPtr.expired()) {
    return nullptr;
  }
  return std::dynamic_pointer_cast<OpenGLContext>(_deviceCtxPtr.lock());
}

DeviceContext* GLResource::getDeviceContext() {
  if (_deviceCtxPtr.expired()) {
    return nullptr;
  }
  return (_deviceCtxPtr.lock().get());
}

// TODO(scb) abstract ResourceManager and push getter into Renderer
GLResourceManagerShPtr GLResource::getGLResourceManager() {
  auto OpenGLContext = getOpenGLContext();
  if (OpenGLContext != nullptr) {
    return OpenGLContext->getResourceManager();
  }
  return nullptr;
}

void GLResource::validateDevice_maybe_deprecate(const char* filename,
                                                int lineno,
                                                bool checkThread) {
  // TODO(scb): The Renderer(context/device) should own the Resource's shared_ptr
  // (directly or via RsrcMgr, so unless an object that outlives the Renderer has a
  // pointer to the resource we should never get in a state where the resource is
  // orphaned. Given the current level of resource exposure I'm not convinced we are
  // inthat safe zone yet.
  RUNTIME_EX_ASSERT(!_deviceCtxPtr.expired(),
                    std::string(filename) + ":" + std::to_string(lineno) +
                        " The renderer for a resource of type " +
                        to_string(getResourceType()) +
                        " has been removed. Cannot use resource.");

  // TODO(croot): check that the renderer is a valid renderer for this resource.
  // That means the renderer is the ownere of this resource or is a renderer
  // this resource is shared with.
  DeviceContext* deviceCtx = getDeviceContext();
  CHECK(deviceCtx);

  // TODO(scb):validateRenderer can't be const due to weak_ptr conversion. This would be
  // fixable by having a way to check the active renderer without using shared/weak ptrs
  // again, but that requires confidence that the owning renderer can't exprire while a
  // resource is alive
  if (checkThread && !deviceCtx->isActiveOnCurrentThread()) {
    DeviceContext* activeDeviceCtx = DeviceContext::getCurrentThreadDevice();

    std::stringstream ss;

    ss << filename << ":" << lineno << " The device for the resource of type "
       << getResourceType()
       << " hasn't been properly activated on the current thread - threadId: "
       << std::this_thread::get_id()
       << " Cannot use resource. DeviceContext : " << std::hex << deviceCtx
       << " - gpuId : " << deviceCtx->getGpuId()
       << ". Current active device: " << std::hex << activeDeviceCtx
       << " - gpuId: " << (activeDeviceCtx ? activeDeviceCtx->getGpuId() : -1);

    THROW_RUNTIME_EX(ss.str());
  }
}

void GLResource::validateUsability(const char* filename, int lineno, bool checkThread) {
  validateDevice_maybe_deprecate(filename, lineno, checkThread);
  isUsable(filename, lineno);
}

void GLResource::isUsable(const char* filename, int lineno) const {
  RUNTIME_EX_ASSERT(
      _usable == true,
      std::string(filename) + ":" + std::to_string(lineno) + " The resource of type " +
          to_string(getResourceType()) +
          " is not usable. Cannot use resource. This could be a result of the "
          "resource being uninitialized, an error occurred during initialization, or the "
          "resource was "
          "cleaned up or flagged unusable by an outside source.");
}

void GLResource::cleanupResource() {
  if (isUsableOnThread()) {
    _cleanupResource();
  } else if (isUsable()) {
    // TODO(croot): do we automatically put the context on the current thread
    // to do a proper cleanup?
    THROW_RUNTIME_EX(
        "Trying to clean up resource, but render context isn't activated on the current "
        "thread.");
  } else {
    _makeEmpty();
  }

  setUnusable();
}

const GLResourceShPtr GLResource::getSharedResourceFromPtr(const GLResource* rsrc) {
  auto rsrcMgr = getGLResourceManager();
  if (!rsrcMgr) {
    return nullptr;
  }
  return rsrcMgr->getSharedResourcePtr(rsrc);
}

}  // namespace GL
}  // namespace GfxDriver
