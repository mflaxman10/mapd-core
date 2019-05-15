#include "Enums.h"
#include <glbinding/gl/bitfield.h>
#include "../../../RenderError.h"

#include <glog/logging.h>

using namespace gl;

namespace GfxDriver {
namespace GL {

GLBufferAttrType getFltEquivType(const GLBufferAttrType intype) {
  switch (intype) {
    case GLBufferAttrType::INT:
    case GLBufferAttrType::UINT:
    case GLBufferAttrType::FLOAT:
      return GLBufferAttrType::FLOAT;
    case GLBufferAttrType::INT64:
    case GLBufferAttrType::UINT64:
    case GLBufferAttrType::DOUBLE:
      return GLBufferAttrType::DOUBLE;
    default:
      THROW_RUNTIME_EX("Converting the GL type " + to_string(intype) +
                       " to a floating point type is not supported.");
  }
}

std::string to_string(const GLResourceType value) {
  switch (value) {
    case GLResourceType::SHADER:
      return "SHADER";
    case GLResourceType::FRAMEBUFFER:
      return "FRAMEBUFFER";
    case GLResourceType::TEXTURE_2D:
      return "TEXTURE_2D";
    case GLResourceType::TEXTURE_2D_ARRAY:
      return "TEXTURE_2D_ARRAY";
    case GLResourceType::VERTEX_BUFFER:
      return "VERTEX_BUFFER";
    case GLResourceType::INDEX_BUFFER:
      return "INDEX_BUFFER";
    case GLResourceType::UNIFORM_BUFFER:
      return "UNIFORM_BUFFER";
    case GLResourceType::INDIRECT_DRAW_VERTEX_BUFFER:
      return "INDIRECT_DRAW_VERTEX_BUFFER";
    case GLResourceType::INDIRECT_DRAW_INDEX_BUFFER:
      return "INDIRECT_DRAW_INDEX_BUFFER";
    case GLResourceType::PIXEL_BUFFER_2D:
      return "PIXEL_BUFFER_2D";
    case GLResourceType::VERTEXARRAY:
      return "VERTEXARRAY";
    case GLResourceType::SHADER_STORAGE_BUFFER:
      return "SHADER_STORAGE_BUFFER";
  }
  return "";
}

std::string to_string(const GLBufferLayoutType value) {
  switch (value) {
    case GLBufferLayoutType::INTERLEAVED:
      return "INTERLEAVED";
    case GLBufferLayoutType::SEQUENTIAL:
      return "SEQUENTIAL";
    case GLBufferLayoutType::CUSTOM:
      return "CUSTOM";
  }
  return "";
}

std::string to_string(const GLBufferAttrType value) {
  switch (value) {
    case GLBufferAttrType::UINT:
      return "UINT";
    case GLBufferAttrType::VEC2UI:
      return "VEC2UI";
    case GLBufferAttrType::VEC3UI:
      return "VEC3UI";
    case GLBufferAttrType::VEC4UI:
      return "VEC4UI";
    case GLBufferAttrType::INT:
      return "INT";
    case GLBufferAttrType::VEC2I:
      return "VEC2I";
    case GLBufferAttrType::VEC3I:
      return "VEC3I";
    case GLBufferAttrType::VEC4I:
      return "VEC4I";
    case GLBufferAttrType::FLOAT:
      return "FLOAT";
    case GLBufferAttrType::VEC2F:
      return "VEC2F";
    case GLBufferAttrType::VEC3F:
      return "VEC3F";
    case GLBufferAttrType::VEC4F:
      return "VEC4F";
    case GLBufferAttrType::DOUBLE:
      return "DOUBLE";
    case GLBufferAttrType::VEC2D:
      return "VEC2D";
    case GLBufferAttrType::VEC3D:
      return "VEC3D";
    case GLBufferAttrType::VEC4D:
      return "VEC4D";
    case GLBufferAttrType::UINT64:
      return "UINT64";
    case GLBufferAttrType::VEC2UI64:
      return "VEC2UI64";
    case GLBufferAttrType::VEC3UI64:
      return "VEC3UI64";
    case GLBufferAttrType::VEC4UI64:
      return "VEC4UI64";
    case GLBufferAttrType::INT64:
      return "INT64";
    case GLBufferAttrType::VEC2I64:
      return "VEC2I64";
    case GLBufferAttrType::VEC3I64:
      return "VEC3I64";
    case GLBufferAttrType::VEC4I64:
      return "VEC4I64";
    case GLBufferAttrType::MAT3x2F:
      return "MAT3x2F";
    case GLBufferAttrType::MAT3x2D:
      return "MAT3x2D";
    case GLBufferAttrType::MAX_GL_BUFFER_ATTR_TYPE:
      return "MAX_GL_BUFFER_ATTR_TYPE";
  }
  return "";
}

GLbitfield buildBufferStorageMask(BufferAccessType accessType,
                                  BufferAccessFreq accessFreq) {
  GLbitfield flags = static_cast<GLbitfield>(BufferStorageMask::GL_NONE_BIT);
  switch (accessFreq) {
    case BufferAccessFreq::kStatic:
      if (accessType == BufferAccessType::kHostVisible) {
        flags |= static_cast<GLbitfield>(BufferStorageMask::GL_MAP_READ_BIT);
      }
      break;
    case BufferAccessFreq::kDynamic:
      flags |= static_cast<GLbitfield>(BufferStorageMask::GL_DYNAMIC_STORAGE_BIT);
      if (accessType == BufferAccessType::kHostVisible) {
        flags |= static_cast<GLbitfield>(BufferStorageMask::GL_MAP_READ_BIT);
      }
      break;
  }
  return flags;
}

std::string to_string(const ShaderBlockLayoutType value) {
  switch (value) {
    case ShaderBlockLayoutType::PACKED:
      return "PACKED";
    case ShaderBlockLayoutType::SHARED:
      return "SHARED";
    case ShaderBlockLayoutType::STD140:
      return "STD140";
    case ShaderBlockLayoutType::STD430:
      return "STD430";
  }
  return "";
}

std::string to_string(const StorageQualifier value) {
  switch (value) {
    case StorageQualifier::IN:
      return "IN";
    case StorageQualifier::OUT:
      return "OUT";
    case StorageQualifier::UNIFORM:
      return "UNIFORM";
    case StorageQualifier::BUFFER:
      return "BUFFER";
  }
  return "";
}

// clang-format off
static constexpr std::array<GLPixelFormat, static_cast<size_t>(PixelFormat::kCOUNT)> glPixelFormats{
//    internalFormat             pixelFormat           pixelType
    {{gl::GL_R8,                 gl::GL_RED,           gl::GL_UNSIGNED_BYTE},                     // 0 kR8
     {gl::GL_RG8,                gl::GL_RG,            gl::GL_UNSIGNED_BYTE},                     // 1 kRG8
     {gl::GL_RGB8,               gl::GL_RGB,           gl::GL_UNSIGNED_BYTE},                     // 2 kRGB8
     {gl::GL_RGBA8,              gl::GL_RGBA,          gl::GL_UNSIGNED_BYTE},                     // 3 kRGBA8
     {gl::GL_R32UI,              gl::GL_RED_INTEGER,   gl::GL_UNSIGNED_INT},                      // 4 kR32UI
     {gl::GL_R32I,               gl::GL_RED_INTEGER,   gl::GL_INT},                               // 5 kR32I
     {gl::GL_DEPTH_COMPONENT24,  gl::GL_DEPTH,         gl::GL_UNSIGNED_INT},                      // 6 kDepth24
     {gl::GL_DEPTH_COMPONENT32F, gl::GL_DEPTH,         gl::GL_FLOAT},                             // 7 kDepth32F
     {gl::GL_DEPTH24_STENCIL8,   gl::GL_DEPTH_STENCIL, gl::GL_UNSIGNED_INT_24_8},                 // 8 kDepth24Stencil8
     {gl::GL_DEPTH32F_STENCIL8,  gl::GL_DEPTH_STENCIL, gl::GL_FLOAT_32_UNSIGNED_INT_24_8_REV}}};  // 9 kDepth32FStencil8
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

}  // namespace GfxDriver

std::ostream& operator<<(std::ostream& os, const GfxDriver::GL::GLResourceType value) {
  os << GfxDriver::GL::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os,
                         const GfxDriver::GL::GLBufferLayoutType value) {
  os << GfxDriver::GL::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const GfxDriver::GL::GLBufferAttrType value) {
  os << GfxDriver::GL::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os,
                         const GfxDriver::GL::ShaderBlockLayoutType value) {
  os << GfxDriver::GL::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const GfxDriver::GL::StorageQualifier value) {
  os << GfxDriver::GL::to_string(value);
  return os;
}
