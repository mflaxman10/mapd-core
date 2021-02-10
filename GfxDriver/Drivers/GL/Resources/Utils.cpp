#include "Utils.h"
#include "../CheckGLError.h"
#include "Enums.h"

#include <glbinding/gl/functions.h>

namespace gfx {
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
  CHECK_GL_ERROR(
      glTexParameteri(target,
                      gl::GL_TEXTURE_MIN_FILTER,
                      samplerFilterModeToGLEnum(samplerState.min_filter_mode)));
  CHECK_GL_ERROR(
      glTexParameteri(target,
                      gl::GL_TEXTURE_MAG_FILTER,
                      samplerFilterModeToGLEnum(samplerState.mag_filter_mode)));
  CHECK_GL_ERROR(glTexParameteri(
      target, gl::GL_TEXTURE_WRAP_S, samplerWrapModeToGLEnum(samplerState.wrap_mode_s)));
  CHECK_GL_ERROR(glTexParameteri(
      target, gl::GL_TEXTURE_WRAP_T, samplerWrapModeToGLEnum(samplerState.wrap_mode_t)));
}

}  // namespace GL
}  // namespace gfx
