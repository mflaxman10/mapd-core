#include "Utils.h"
#include "../MapDGL.h"
#include "Enums.h"

#include <glbinding/gl/functions.h>

namespace GfxDriver {
namespace GL {

const OpenGLContext& getOpenGLContext(const Resource* resource) {
  return dynamic_cast<const OpenGLContext&>(resource->getDeviceContext());
}

OpenGLContext& getOpenGLContextNonConst(const Resource* resource) {
  return const_cast<OpenGLContext&>(
      dynamic_cast<const OpenGLContext&>(resource->getDeviceContext()));
}

void applyTextureSamplerState(const TextureSamplerState& samplerState,
                              gl::GLenum target) {
  MAPD_CHECK_GL_ERROR(
      glTexParameteri(target,
                      gl::GL_TEXTURE_MIN_FILTER,
                      samplerFilterModeToGLEnum(samplerState.minFilterMode)));
  MAPD_CHECK_GL_ERROR(
      glTexParameteri(target,
                      gl::GL_TEXTURE_MAG_FILTER,
                      samplerFilterModeToGLEnum(samplerState.magFilterMode)));
  MAPD_CHECK_GL_ERROR(glTexParameteri(
      target, gl::GL_TEXTURE_WRAP_S, samplerWrapModeToGLEnum(samplerState.wrapModeS)));
  MAPD_CHECK_GL_ERROR(glTexParameteri(
      target, gl::GL_TEXTURE_WRAP_T, samplerWrapModeToGLEnum(samplerState.wrapModeT)));
}

}  // namespace GL
}  // namespace GfxDriver
