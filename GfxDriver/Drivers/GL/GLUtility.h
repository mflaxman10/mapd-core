#ifndef GFXDRIVER_GL_GLUTILITY_H_
#define GFXDRIVER_GL_GLUTILITY_H_

#include <glbinding/gl/enum.h>

#include <cstdint>

namespace GfxDriver {
namespace GL {

uint32_t pixelTypeSize(gl::GLenum pixelType);

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_GLUTILITY_H_
