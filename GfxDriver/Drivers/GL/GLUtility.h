#ifndef GFXDRIVER_GL_GLUTILITY_H_
#define GFXDRIVER_GL_GLUTILITY_H_

#include <glbinding/gl/enum.h>

#include <cstdint>

namespace gfx {
namespace GL {

uint32_t pixelTypeSize(gl::GLenum pixelType);

}  // namespace GL
}  // namespace gfx

#endif  // GFXDRIVER_GL_GLUTILITY_H_
