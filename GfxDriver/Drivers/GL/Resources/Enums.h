#pragma once

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

#include "GfxDriver/Resources/Enums.h"

namespace GfxDriver {
namespace GL {

gl::GLenum samplerFilterModeToGLEnum(const SamplerFilterMode value);
gl::GLenum samplerWrapModeToGLEnum(const SamplerWrapMode value);

gl::GLbitfield buildBufferStorageMask(BufferAccessType access_type,
                                      BufferAccessFreq access_freq);

struct GLPixelFormat {
  gl::GLenum internal_format;
  gl::GLenum pixel_format;
  gl::GLenum pixel_type;
};

const GLPixelFormat& pixelFormatToGLEnum(const PixelFormat value);

}  // namespace GL
}  // namespace GfxDriver
