#include "Enums.h"
#include <glbinding/gl/bitfield.h>

#include "Logger/Logger.h"

using namespace gl;

namespace gfx {
namespace GL {

GLbitfield buildBufferStorageMask(BufferAccessType accessType,
                                  BufferAccessFreq accessFreq) {
  GLbitfield flags = static_cast<GLbitfield>(BufferStorageMask::GL_NONE_BIT);

  switch (accessType) {
    case BufferAccessType::kHostVisible: {
      flags |= static_cast<GLbitfield>(BufferStorageMask::GL_MAP_READ_BIT);

      switch (accessFreq) {
        case BufferAccessFreq::kDynamic: {
          flags |= static_cast<GLbitfield>(BufferStorageMask::GL_MAP_WRITE_BIT);

          // TODO(croot): if writes are only done via the mapping, then
          // DYNAMIC_STORAGE_BIT doesn't have to be set.
          flags |= static_cast<GLbitfield>(BufferStorageMask::GL_DYNAMIC_STORAGE_BIT);
        } break;
        case BufferAccessFreq::kStatic:
          // noop
          break;
      }

      // NOTE: Current use-cases of host-mapped buffers on the GL side unmap before any GL
      // use. Unmapping seems to do an implicit sync under the hood, which means we don't
      // have to include the GL_MAP_PERSISTENT_BIT nor GL_MAP_COHERENT_BITs here. But if
      // we find a need to include those bits, be sure to read up on the synchronization
      // details here:
      // https://www.khronos.org/opengl/wiki/Buffer_Object#Persistent_mapping
    } break;
    case BufferAccessType::kDeviceLocal:
    case BufferAccessType::kExternalApi: {
      switch (accessFreq) {
        case BufferAccessFreq::kDynamic:
          flags |= static_cast<GLbitfield>(BufferStorageMask::GL_DYNAMIC_STORAGE_BIT);
          break;
        case BufferAccessFreq::kStatic:
          // for device-local static, we leave the flags = 0
          break;
      }
    } break;
    case BufferAccessType::kHostVisibleCached:
      CHECK(false) << "Host Visible Cached buffers not supported on GL";
  }

  return flags;
}

// clang-format off
static constexpr std::array<GLPixelFormat, static_cast<size_t>(PixelFormat::kCOUNT)> glPixelFormats{
//    internalFormat             pixelFormat             pixelType
    {{gl::GL_R8,                 gl::GL_RED,             gl::GL_UNSIGNED_BYTE},                     // 0 kR8
     {gl::GL_RG8,                gl::GL_RG,              gl::GL_UNSIGNED_BYTE},                     // 1 kRG8
     {gl::GL_RGBA8,              gl::GL_RGBA,            gl::GL_UNSIGNED_BYTE},                     // 2 kRGBA8
     {gl::GL_R32UI,              gl::GL_RED_INTEGER,     gl::GL_UNSIGNED_INT},                      // 3 kR32UI
     {gl::GL_R32I,               gl::GL_RED_INTEGER,     gl::GL_INT},                               // 4 kR32I
     {gl::GL_DEPTH_COMPONENT24,  gl::GL_DEPTH_COMPONENT, gl::GL_UNSIGNED_INT},                      // 5 kDepth
     {gl::GL_DEPTH_COMPONENT32F, gl::GL_DEPTH_COMPONENT, gl::GL_FLOAT},                             // 6 kDepthHighP
     {gl::GL_DEPTH24_STENCIL8,   gl::GL_DEPTH_STENCIL,   gl::GL_UNSIGNED_INT_24_8},                 // 7 kDepthStencil
     {gl::GL_DEPTH32F_STENCIL8,  gl::GL_DEPTH_STENCIL,   gl::GL_FLOAT_32_UNSIGNED_INT_24_8_REV}}};  // 8 kDepthStencilHighP
// clang-format on

static constexpr std::array<gl::GLenum, 2> glSamplerFilterModes{
    {gl::GL_NEAREST, gl::GL_LINEAR}};

static constexpr std::array<gl::GLenum, static_cast<size_t>(SamplerWrapMode::kCOUNT)>
    glSamplerWrapModes{{gl::GL_REPEAT,
                        gl::GL_MIRRORED_REPEAT,
                        gl::GL_CLAMP_TO_EDGE,
                        gl::GL_CLAMP_TO_BORDER}};

const GLPixelFormat& pixelFormatToGLEnum(const PixelFormat value) {
  CHECK(value < PixelFormat::kCOUNT);
  return glPixelFormats[static_cast<int>(value)];
}

gl::GLenum samplerFilterModeToGLEnum(const SamplerFilterMode value) {
  return glSamplerFilterModes[static_cast<int>(value)];
}

gl::GLenum samplerWrapModeToGLEnum(const SamplerWrapMode value) {
  CHECK(value < SamplerWrapMode::kCOUNT);
  return glSamplerWrapModes[static_cast<int>(value)];
}

}  // namespace GL
}  // namespace gfx
