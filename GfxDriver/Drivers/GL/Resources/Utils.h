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

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_UTILS_H_
