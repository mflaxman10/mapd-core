#ifndef GFXDRIVER_GL_UTILS_H_
#define GFXDRIVER_GL_UTILS_H_

#include <glbinding/gl/types.h>
#include "Types.h"

namespace GfxDriver {
namespace GL {

void applyTextureSamplerState(const TextureSamplerState& samplerState, gl::GLenum target);

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_TYPES_H_
