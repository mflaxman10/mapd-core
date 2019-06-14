#ifndef GFXDRIVER_GL_RESOURCES_ENUMS_H_
#define GFXDRIVER_GL_RESOURCES_ENUMS_H_

#include <GfxDriver/Enums.h>

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

namespace GfxDriver {
namespace GL {

gl::GLenum samplerFilterModeToGLEnum(const SamplerFilterMode value);
gl::GLenum samplerWrapModeToGLEnum(const SamplerWrapMode value);

gl::GLbitfield buildBufferStorageMask(BufferAccessType accessType,
                                      BufferAccessFreq accessFreq);

struct GLPixelFormat {
  gl::GLenum internalFormat;
  gl::GLenum pixelFormat;
  gl::GLenum pixelType;
};

const GLPixelFormat& pixelFormatToGLEnum(const PixelFormat value);

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_ENUMS_H_
