#include "GLResource.h"

#include "../GLResourceManager.h"
#include "../OpenGLContext.h"

namespace GfxDriver {
namespace GL {

GLResource::GLResource(const DeviceContext& deviceCtx, GLResourceType rsrcType)
    : _deviceCtx(deviceCtx), _usable(false), _rsrcType(rsrcType) {}

UniqueResourceId GLResource::getRsrcId() const {
  return std::make_pair(_deviceCtx.getGpuId(), _rsrcId);
}

bool GLResource::isUsable() const {
  return _usable;
}

bool GLResource::isUsableOnThread() const {
  return (isUsable() && _deviceCtx.isActiveOnCurrentThread());
}

const OpenGLContext& GLResource::getOpenGLContext() const {
  return dynamic_cast<const OpenGLContext&>(_deviceCtx);
}

OpenGLContext& GLResource::getOpenGLContextNonConst() const {
  return const_cast<OpenGLContext&>(dynamic_cast<const OpenGLContext&>(_deviceCtx));
}

const DeviceContext& GLResource::getDeviceContext() const {
  return _deviceCtx;
}

// TODO(scb) abstract ResourceManager and push getter into DeviceContext
const GLResourceManager& GLResource::getResourceManager() const {
  return getOpenGLContext().getResourceManager();
}

void GLResource::validateUsability(const char* filename, int lineno, bool checkThread) {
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
        "Trying to clean up resource, but DeviceContext isn't activated on the current "
        "thread.");
  } else {
    _makeEmpty();
  }

  setUnusable();
}

const GLResourceShPtr GLResource::getSharedResourceFromPtr(const GLResource* rsrc) {
  return getResourceManager().getSharedResourcePtr(rsrc);
}

}  // namespace GL
}  // namespace GfxDriver
