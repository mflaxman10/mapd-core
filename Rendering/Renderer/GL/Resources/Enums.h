#ifndef RENDERING_GL_RESOURCES_ENUMS_H_
#define RENDERING_GL_RESOURCES_ENUMS_H_

#include <glbinding/gl/enum.h>
#include <string>

namespace Rendering {
namespace GL {
namespace Resources {

enum class GLResourceType {
  SHADER = 0,
  FRAMEBUFFER,
  RENDERBUFFER,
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

enum class GLBufferType {
  VERTEX_BUFFER = 0,
  PIXEL_BUFFER_2D,
  UNIFORM_BUFFER,
  INDEX_BUFFER,
  INDIRECT_DRAW_VERTEX_BUFFER,
  INDIRECT_DRAW_INDEX_BUFFER,
  SHADER_STORAGE_BUFFER
};

enum class GLBufferLayoutType { INTERLEAVED = 0, SEQUENTIAL, CUSTOM };

enum class GLBufferAttrType {
  UINT = 0,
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

GLBufferAttrType getFltEquivType(const GLBufferAttrType intype);

// see: https://www.opengl.org/wiki/Interface_Block_(GLSL)#Memory_layout
// for a description of the different layout types
enum class ShaderBlockLayoutType { PACKED = 0, SHARED, STD140, STD430 };

// Storage qualifiers for interface blocks: see
// https://www.opengl.org/wiki/Interface_Block_(GLSL)#Syntax
enum class StorageQualifier {
  IN = 0,
  OUT,
  UNIFORM,
  BUFFER  // only opengl 4.3 and later
};

enum class FboBind {
  READ = static_cast<int>(gl::GL_READ_FRAMEBUFFER),
  DRAW = static_cast<int>(gl::GL_DRAW_FRAMEBUFFER),
  READ_AND_DRAW = static_cast<int>(gl::GL_FRAMEBUFFER)
};

// TODO(croot): expose enums for buffer access hints
enum class BufferAccessType { READ = 0, WRITE, READ_AND_WRITE, COPY };
enum class BufferAccessFreq { STREAM = 0, STATIC, DYNAMIC };

gl::GLenum getBufferUsage(BufferAccessType accessType, BufferAccessFreq accessFreq);

std::string to_string(const GLResourceType value);
std::string to_string(const GLBufferLayoutType value);
std::string to_string(const GLBufferAttrType value);
std::string to_string(const BufferAccessType value);
std::string to_string(const BufferAccessFreq value);
std::string to_string(const ShaderBlockLayoutType value);
std::string to_string(const StorageQualifier value);

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

std::ostream& operator<<(std::ostream& os,
                         const Rendering::GL::Resources::GLResourceType value);
std::ostream& operator<<(std::ostream& os,
                         const Rendering::GL::Resources::GLBufferLayoutType value);
std::ostream& operator<<(std::ostream& os,
                         const Rendering::GL::Resources::GLBufferAttrType value);
std::ostream& operator<<(std::ostream& os,
                         const Rendering::GL::Resources::BufferAccessType value);
std::ostream& operator<<(std::ostream& os,
                         const Rendering::GL::Resources::BufferAccessFreq value);
std::ostream& operator<<(std::ostream& os,
                         const Rendering::GL::Resources::ShaderBlockLayoutType value);
std::ostream& operator<<(std::ostream& os,
                         const Rendering::GL::Resources::StorageQualifier value);

#endif  // RENDERING_GL_RESOURCES_ENUMS_H_
