#ifndef RENDERING_GL_GLUTILITY_H_
#define RENDERING_GL_GLUTILITY_H_

#include <glbinding/gl/enum.h>

#include <cstdint>

namespace Rendering {
namespace GL {

uint32_t pixelTypeSize(gl::GLenum pixelType);

}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_GLUTILITY_H_
