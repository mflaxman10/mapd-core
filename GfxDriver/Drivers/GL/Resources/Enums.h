#ifndef GFXDRIVER_GL_RESOURCES_ENUMS_H_
#define GFXDRIVER_GL_RESOURCES_ENUMS_H_

#include <GfxDriver/Enums.h>

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>
#include <string>

namespace GfxDriver {
namespace GL {

enum class GLResourceType : uint8_t {
  SHADER,
  FRAMEBUFFER,
  TEXTURE_2D,
  TEXTURE_2D_ARRAY,
  VERTEX_BUFFER,
  INDEX_BUFFER,
  UNIFORM_BUFFER,
  PIXEL_BUFFER_2D,
  INDIRECT_DRAW_VERTEX_BUFFER,
  INDIRECT_DRAW_INDEX_BUFFER,
  VERTEXARRAY,
  SHADER_STORAGE_BUFFER
};

enum class GLBufferType : uint8_t {
  VERTEX_BUFFER,
  PIXEL_BUFFER_2D,
  UNIFORM_BUFFER,
  INDEX_BUFFER,
  INDIRECT_DRAW_VERTEX_BUFFER,
  INDIRECT_DRAW_INDEX_BUFFER,
  SHADER_STORAGE_BUFFER
};

enum class GLBufferLayoutType : uint8_t { INTERLEAVED, SEQUENTIAL, CUSTOM };

enum class GLBufferAttrType : uint8_t {
  UINT,
  VEC2UI,
  VEC3UI,
  VEC4UI,

  INT,
  VEC2I,
  VEC3I,
  VEC4I,

  FLOAT,
  VEC2F,
  VEC3F,
  VEC4F,

  DOUBLE,
  VEC2D,
  VEC3D,
  VEC4D,

  UINT64,
  VEC2UI64,
  VEC3UI64,
  VEC4UI64,

  INT64,
  VEC2I64,
  VEC3I64,
  VEC4I64,

  MAT3x2F,
  MAT3x2D,

  MAX_GL_BUFFER_ATTR_TYPE  // ALWAYS LEAVE THIS LAST, AND DO NOT USE
};

template <GLBufferAttrType dataType>
struct GLBufferAttrTypeSelector {
  using type = void;
  static const int numComponents = 1;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::UINT> {
  using type = unsigned int;
  static const int numComponents = 1;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::VEC2UI> {
  using type = unsigned int;
  static const int numComponents = 2;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::VEC3UI> {
  using type = unsigned int;
  static const int numComponents = 3;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::VEC4UI> {
  using type = unsigned int;
  static const int numComponents = 4;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::INT> {
  using type = int;
  static const int numComponents = 1;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::VEC2I> {
  using type = int;
  static const int numComponents = 2;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::VEC3I> {
  using type = int;
  static const int numComponents = 3;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::VEC4I> {
  using type = int;
  static const int numComponents = 4;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::FLOAT> {
  using type = float;
  static const int numComponents = 1;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::VEC2F> {
  using type = float;
  static const int numComponents = 2;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::VEC3F> {
  using type = float;
  static const int numComponents = 3;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::VEC4F> {
  using type = float;
  static const int numComponents = 4;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::DOUBLE> {
  using type = double;
  static const int numComponents = 1;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::VEC2D> {
  using type = double;
  static const int numComponents = 2;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::VEC3D> {
  using type = double;
  static const int numComponents = 3;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::VEC4D> {
  using type = double;
  static const int numComponents = 4;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::UINT64> {
  using type = uint64_t;
  static const int numComponents = 1;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::VEC2UI64> {
  using type = uint64_t;
  static const int numComponents = 2;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::VEC3UI64> {
  using type = uint64_t;
  static const int numComponents = 3;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::VEC4UI64> {
  using type = uint64_t;
  static const int numComponents = 4;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::INT64> {
  using type = int64_t;
  static const int numComponents = 1;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::VEC2I64> {
  using type = int64_t;
  static const int numComponents = 2;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::VEC3I64> {
  using type = int64_t;
  static const int numComponents = 3;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::VEC4I64> {
  using type = int64_t;
  static const int numComponents = 4;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::MAT3x2F> {
  using type = float;
  static const int numComponents = 6;
};
template <>
struct GLBufferAttrTypeSelector<GLBufferAttrType::MAT3x2D> {
  using type = double;
  static const int numComponents = 6;
};

GLBufferAttrType getFltEquivType(const GLBufferAttrType intype);

// see: https://www.opengl.org/wiki/Interface_Block_(GLSL)#Memory_layout
// for a description of the different layout types
enum class ShaderBlockLayoutType : uint8_t { PACKED, SHARED, STD140, STD430 };

// Storage qualifiers for interface blocks: see
// https://www.opengl.org/wiki/Interface_Block_(GLSL)#Syntax
enum class StorageQualifier : uint8_t {
  IN,
  OUT,
  UNIFORM,
  BUFFER  // only opengl 4.3 and later
};

enum class FboBind : int32_t {
  READ = static_cast<int32_t>(gl::GL_READ_FRAMEBUFFER),
  DRAW = static_cast<int32_t>(gl::GL_DRAW_FRAMEBUFFER),
  READ_AND_DRAW = static_cast<int32_t>(gl::GL_FRAMEBUFFER)
};

enum class BufferAccessType : uint8_t {
  // Buffer can be written to or read from. In OpenGL this means the buffer
  // can be mapped or written to by a Draw call. In other Vulkan it will need to be
  // staged.
  HOST_VISIBLE,

  // Buffer is only accessible from the GPU, and cannot be read from or
  // written to by the host.
  DEVICE_LOCAL
};
enum class BufferAccessFreq : uint8_t { STATIC, DYNAMIC };

gl::GLbitfield buildBufferStorageMask(BufferAccessType accessType,
                                      BufferAccessFreq accessFreq);

std::string to_string(const GLResourceType value);
std::string to_string(const GLBufferLayoutType value);
std::string to_string(const GLBufferAttrType value);
std::string to_string(const BufferAccessType value);
std::string to_string(const BufferAccessFreq value);
std::string to_string(const ShaderBlockLayoutType value);
std::string to_string(const StorageQualifier value);

struct GLPixelFormat {
  gl::GLenum internalFormat;
  gl::GLenum pixelFormat;
  gl::GLenum pixelType;
};

const GLPixelFormat& pixelFormatToGLEnum(const PixelFormat format);

}  // namespace GL
}  // namespace GfxDriver

std::ostream& operator<<(std::ostream& os, const GfxDriver::GL::GLResourceType value);
std::ostream& operator<<(std::ostream& os, const GfxDriver::GL::GLBufferLayoutType value);
std::ostream& operator<<(std::ostream& os, const GfxDriver::GL::GLBufferAttrType value);
std::ostream& operator<<(std::ostream& os, const GfxDriver::GL::BufferAccessType value);
std::ostream& operator<<(std::ostream& os, const GfxDriver::GL::BufferAccessFreq value);
std::ostream& operator<<(std::ostream& os,
                         const GfxDriver::GL::ShaderBlockLayoutType value);
std::ostream& operator<<(std::ostream& os, const GfxDriver::GL::StorageQualifier value);

#endif  // GFXDRIVER_GL_RESOURCES_ENUMS_H_
