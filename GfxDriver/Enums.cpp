#include "Enums.h"
#include "RenderError.h"

namespace GfxDriver {

std::string to_string(const ResourceType value) {
  switch (value) {
    case ResourceType::kShader:
      return "Shader";
    case ResourceType::kFramebuffer:
      return "Framebuffer";
    case ResourceType::kTexture2d:
      return "Texture2d";
    case ResourceType::kTexture2dArray:
      return "Texture2dArray";
    case ResourceType::kVertexBuffer:
      return "VertexBuffer";
    case ResourceType::kIndexBuffer:
      return "IndexBuffer";
    case ResourceType::kUniformBuffer:
      return "UniformBuffer";
    case ResourceType::kPixelBuffer2d:
      return "PixelBuffer2d";
    case ResourceType::kIndirectDrawVertexBuffer:
      return "IndirectDrawVertexBuffer";
    case ResourceType::kIndirectDrawIndexBuffer:
      return "IndirectDrawIndexBuffer";
    case ResourceType::kVertexArray:
      return "VertexArray";
    case ResourceType::kShaderStorageBuffer:
      return "ShaderStorageBuffer";
  }
  return "";
}

std::string to_string(const PixelFormat value) {
  switch (value) {
    case PixelFormat::kR8:
      return "R8";
    case PixelFormat::kRG8:
      return "RG8";
    case PixelFormat::kRGB8:
      return "RGB8";
    case PixelFormat::kRGBA8:
      return "RGBA8";
    case PixelFormat::kR32UI:
      return "R32UI";
    case PixelFormat::kR32I:
      return "R32I";
    case PixelFormat::kDepth24:
      return "Depth24";
    case PixelFormat::kDepth32F:
      return "Depth32F";
    case PixelFormat::kDepth24Stencil8:
      return "Depth24Stencil8";
    case PixelFormat::kDepth32FStencil8:
      return "Depth32FStencil8";
    case PixelFormat::kCOUNT:
      CHECK(false);
  }
  return "";
}

std::string to_string(const BufferAccessType value) {
  switch (value) {
    case BufferAccessType::kHostVisible:
      return "Host Visible";
    case BufferAccessType::kDeviceLocal:
      return "Device Local";
  }
  return "";
}

std::string to_string(const BufferAccessFreq value) {
  switch (value) {
    case BufferAccessFreq::kStatic:
      return "Static";
    case BufferAccessFreq::kDynamic:
      return "Dynamic";
  }
  return "";
}

std::string to_string(const SamplerFilterMode value) {
  switch (value) {
    case SamplerFilterMode::kNearest:
      return "Nearest";
    case SamplerFilterMode::kLinear:
      return "Linear";
  }
  return "";
}

std::string to_string(const SamplerMipmapMode value) {
  switch (value) {
    case SamplerMipmapMode::kNearest:
      return "Nearest";
    case SamplerMipmapMode::kLinear:
      return "Linear";
  }
  return "";
}

std::string to_string(const SamplerWrapMode value) {
  switch (value) {
    case SamplerWrapMode::kRepeat:
      return "Repeat";
    case SamplerWrapMode::kMirrorRepeat:
      return "Mirror Repeat";
    case SamplerWrapMode::kClampEdge:
      return "Clamp Edge";
    case SamplerWrapMode::kClampBorder:
      return "Clamp Border";
    default:
      CHECK(false);
  }
  return "";
}

std::string to_string(const BufferLayoutType value) {
  switch (value) {
    case BufferLayoutType::kInterleaved:
      return "INTERLEAVED";
    case BufferLayoutType::kSequential:
      return "SEQUENTIAL";
    case BufferLayoutType::kCustom:
      return "CUSTOM";
  }
  return "";
}

std::string to_string(const BufferAttrType value) {
  switch (value) {
    case BufferAttrType::kUint:
      return "UINT";
    case BufferAttrType::kVec2ui:
      return "VEC2UI";
    case BufferAttrType::kVec3ui:
      return "VEC3UI";
    case BufferAttrType::kVec4ui:
      return "VEC4UI";
    case BufferAttrType::kInt:
      return "INT";
    case BufferAttrType::kVec2i:
      return "VEC2I";
    case BufferAttrType::kVec3i:
      return "VEC3I";
    case BufferAttrType::kVec4i:
      return "VEC4I";
    case BufferAttrType::kFloat:
      return "FLOAT";
    case BufferAttrType::kVec2f:
      return "VEC2F";
    case BufferAttrType::kVec3f:
      return "VEC3F";
    case BufferAttrType::kVec4f:
      return "VEC4F";
    case BufferAttrType::kDouble:
      return "DOUBLE";
    case BufferAttrType::kVec2d:
      return "VEC2D";
    case BufferAttrType::kVec3d:
      return "VEC3D";
    case BufferAttrType::kVec4d:
      return "VEC4D";
    case BufferAttrType::kUint64:
      return "UINT64";
    case BufferAttrType::kVec2ui64:
      return "VEC2UI64";
    case BufferAttrType::kVec3ui64:
      return "VEC3UI64";
    case BufferAttrType::kVec4ui64:
      return "VEC4UI64";
    case BufferAttrType::kInt64:
      return "INT64";
    case BufferAttrType::kVec2i64:
      return "VEC2I64";
    case BufferAttrType::kVec3i64:
      return "VEC3I64";
    case BufferAttrType::kVec4i64:
      return "VEC4I64";
    case BufferAttrType::kMat3x2f:
      return "MAT3x2F";
    case BufferAttrType::kMat3x2d:
      return "MAT3x2D";
    case BufferAttrType::kCOUNT:
      CHECK(false);
  }
  return "";
}

std::string to_string(const ShaderBlockLayoutType value) {
  switch (value) {
    case ShaderBlockLayoutType::kStd140:
      return "STD140";
    case ShaderBlockLayoutType::kStd430:
      return "STD430";
  }
  return "";
}

std::string to_string(const ShaderBlockStorageQualifierType value) {
  switch (value) {
    case ShaderBlockStorageQualifierType::kUniform:
      return "UNIFORM";
    case ShaderBlockStorageQualifierType::kBuffer:
      return "BUFFER";
  }
  return "";
}

uint32_t pixelFormatDataSize(const PixelFormat value) {
  switch (value) {
    case PixelFormat::kR8:
      return 1;
    case PixelFormat::kRG8:
      return 2;
    case PixelFormat::kRGB8:
      return 3;
    case PixelFormat::kRGBA8:
      return 4;
    case PixelFormat::kR32UI:
      return 4;
    case PixelFormat::kR32I:
      return 4;
    case PixelFormat::kDepth24:
    case PixelFormat::kDepth32F:
    case PixelFormat::kDepth24Stencil8:
    case PixelFormat::kDepth32FStencil8:
      CHECK(false);  // we should never ask for the size for these
    case PixelFormat::kCOUNT:
      CHECK(false);
  }
  return 0;
}

BufferAttrType getFltEquivType(const BufferAttrType intype) {
  switch (intype) {
    case BufferAttrType::kInt:
    case BufferAttrType::kUint:
    case BufferAttrType::kFloat:
      return BufferAttrType::kFloat;
    case BufferAttrType::kInt64:
    case BufferAttrType::kUint64:
    case BufferAttrType::kDouble:
      return BufferAttrType::kDouble;
    default:
      THROW_RUNTIME_EX("Converting the GL type " + to_string(intype) +
                       " to a floating point type is not supported.");
  }
}

}  // namespace GfxDriver

std::ostream& operator<<(std::ostream& os, const GfxDriver::ResourceType value) {
  os << GfxDriver::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const GfxDriver::PixelFormat value) {
  os << GfxDriver::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const GfxDriver::BufferAccessType value) {
  os << GfxDriver::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const GfxDriver::BufferAccessFreq value) {
  os << GfxDriver::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const GfxDriver::SamplerFilterMode value) {
  os << GfxDriver::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const GfxDriver::SamplerMipmapMode value) {
  os << GfxDriver::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const GfxDriver::SamplerWrapMode value) {
  os << GfxDriver::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const GfxDriver::BufferLayoutType value) {
  os << GfxDriver::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const GfxDriver::BufferAttrType value) {
  os << GfxDriver::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const GfxDriver::ShaderBlockLayoutType value) {
  os << GfxDriver::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os,
                         const GfxDriver::ShaderBlockStorageQualifierType value) {
  os << GfxDriver::to_string(value);
  return os;
}
