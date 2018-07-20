#include "Enums.h"
#include "../../../RenderError.h"

using namespace gl;

namespace Rendering {
namespace GL {
namespace Resources {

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
    case GLResourceType::RENDERBUFFER:
      return "RENDERBUFFER";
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
    default:
      return std::to_string(static_cast<int>(value));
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
    case GLBufferAttrType::MAX_GL_BUFFER_ATTR_TYPE:
      return "MAX_GL_BUFFER_ATTR_TYPE";
  }
  return "";
}

std::string to_string(const BufferAccessType value) {
  switch (value) {
    case BufferAccessType::READ:
      return "READ";
    case BufferAccessType::WRITE:
      return "WRITE";
    case BufferAccessType::READ_AND_WRITE:
      return "READ_AND_WRITE";
    case BufferAccessType::COPY:
      return "COPY";
    default:
      return std::to_string(static_cast<int>(value));
  }

  return "";
}

std::string to_string(const BufferAccessFreq value) {
  switch (value) {
    case BufferAccessFreq::STREAM:
      return "STREAM";
    case BufferAccessFreq::STATIC:
      return "STATIC";
    case BufferAccessFreq::DYNAMIC:
      return "DYNAMIC";
    default:
      return std::to_string(static_cast<int>(value));
  }

  return "";
}

GLenum getBufferUsage(BufferAccessType accessType, BufferAccessFreq accessFreq) {
  switch (accessFreq) {
    case BufferAccessFreq::STREAM:
      switch (accessType) {
        case BufferAccessType::READ:
          return GL_STREAM_READ;
        case BufferAccessType::WRITE:
          return GL_STREAM_DRAW;
        case BufferAccessType::READ_AND_WRITE:
          return GL_STREAM_DRAW;
        case BufferAccessType::COPY:
          return GL_STREAM_COPY;
        default:
          THROW_RUNTIME_EX("Unsupported buffer access type: " + to_string(accessType));
      }
    case BufferAccessFreq::STATIC:
      switch (accessType) {
        case BufferAccessType::READ:
          return GL_STATIC_READ;
        case BufferAccessType::WRITE:
          return GL_STATIC_DRAW;
        case BufferAccessType::READ_AND_WRITE:
          return GL_STATIC_DRAW;
        case BufferAccessType::COPY:
          return GL_STATIC_COPY;
        default:
          THROW_RUNTIME_EX("Unsupported buffer access type: " + to_string(accessType));
      }

    case BufferAccessFreq::DYNAMIC:
      switch (accessType) {
        case BufferAccessType::READ:
          return GL_DYNAMIC_READ;
        case BufferAccessType::WRITE:
          return GL_DYNAMIC_DRAW;
        case BufferAccessType::READ_AND_WRITE:
          return GL_DYNAMIC_DRAW;
        case BufferAccessType::COPY:
          return GL_DYNAMIC_COPY;
        default:
          THROW_RUNTIME_EX("Unsupported buffer access type: " + to_string(accessType));
      }

    default:
      THROW_RUNTIME_EX("Unsupported buffer access frequency type: " +
                       to_string(accessFreq));
  }

  return GL_ZERO;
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
    default:
      return "<ShaderBlockLayoutType " + std::to_string(static_cast<int>(value)) + ">";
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
    default:
      return "<StorageQualifier " + std::to_string(static_cast<int>(value)) + ">";
  }

  return "";
}

}  // namespace Resources

}  // namespace GL

}  // namespace Rendering

std::ostream& operator<<(std::ostream& os,
                         const Rendering::GL::Resources::GLResourceType value) {
  os << Rendering::GL::Resources::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os,
                         const Rendering::GL::Resources::GLBufferLayoutType value) {
  os << Rendering::GL::Resources::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os,
                         const Rendering::GL::Resources::GLBufferAttrType value) {
  os << Rendering::GL::Resources::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os,
                         const Rendering::GL::Resources::BufferAccessType value) {
  os << Rendering::GL::Resources::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os,
                         const Rendering::GL::Resources::BufferAccessFreq value) {
  os << Rendering::GL::Resources::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os,
                         const Rendering::GL::Resources::ShaderBlockLayoutType value) {
  os << Rendering::GL::Resources::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os,
                         const Rendering::GL::Resources::StorageQualifier value) {
  os << Rendering::GL::Resources::to_string(value);
  return os;
}
