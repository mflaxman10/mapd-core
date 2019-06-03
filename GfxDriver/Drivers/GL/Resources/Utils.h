#ifndef GFXDRIVER_GL_RESOURCES_UTILS_H_
#define GFXDRIVER_GL_RESOURCES_UTILS_H_

#include <GfxDriver/Resources/Resource.h>

#include <glbinding/gl/types.h>

#include "../OpenGLContext.h"
#include "Types.h"

namespace GfxDriver {
namespace GL {

const OpenGLContext& getOpenGLContext(const Resource* resource);
OpenGLContext& getOpenGLContextNonConst(const Resource* resource);

void applyTextureSamplerState(const TextureSamplerState& samplerState, gl::GLenum target);

template <typename RESOURCE_TYPE>
const std::shared_ptr<RESOURCE_TYPE> getSharedResourceFromTypePtr(
    const RESOURCE_TYPE* resource) {
  const auto& dc = resource->getDeviceContext();
  const auto& rm = dc.getResourceManager();
  const auto& glrm = static_cast<const GLResourceManager&>(rm);
  auto ptr = glrm.getSharedResourcePtr(resource);
  return std::dynamic_pointer_cast<RESOURCE_TYPE>(ptr);
}

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_UTILS_H_
