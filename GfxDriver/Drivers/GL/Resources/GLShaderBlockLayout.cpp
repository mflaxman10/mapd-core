#include "GLShaderBlockLayout.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

int32_t GLShaderBlockLayout::uniformBufferOffsetAlignment = -1;
int32_t GLShaderBlockLayout::maxUniformBlockSize = -1;

int32_t GLShaderBlockLayout::shaderStorageBufferOffsetAlignment = -1;
int32_t GLShaderBlockLayout::maxShaderStorageBlockSize = -1;

// all shader block layouts must be interleaved, but there are rules for
// the stride/offset for each layout type, hence the reasoning for
// a specific shader block layout.
GLShaderBlockLayout::GLShaderBlockLayout(BufferType bufferType,
                                         ShaderBlockLayoutType layoutType)
    : GLBaseBufferLayout(BufferLayoutType::kInterleaved)
    , _bufferType(bufferType)
    , _layoutType(layoutType)
    , _shaderPtr(nullptr)
    , _addingAttrs(false) {
  if (bufferType == BufferType::kShaderStorageBuffer) {
    CHECK(layoutType == ShaderBlockLayoutType::kStd430);
  } else {
    CHECK(layoutType != ShaderBlockLayoutType::kStd430);
  }
  _itemByteSize = 0;
}

GLShaderBlockLayout::GLShaderBlockLayout(BufferType bufferType,
                                         ShaderBlockLayoutType layoutType,
                                         GLShader* shaderPtr,
                                         uint64_t blockByteSize)
    : GLBaseBufferLayout(BufferLayoutType::kInterleaved)
    , _bufferType(bufferType)
    , _layoutType(layoutType)
    , _shaderPtr(shaderPtr)
    , _addingAttrs(false) {
  _initNumAlignmentBytes();
  _initMaxBlockSize();

  if (bufferType == BufferType::kShaderStorageBuffer) {
    CHECK(layoutType == ShaderBlockLayoutType::kStd430);
  } else {
    CHECK(layoutType != ShaderBlockLayoutType::kStd430);
  }

  RUNTIME_EX_ASSERT(
      shaderPtr != nullptr && blockByteSize > 0,
      "Cannot create a GLShaderBlockLayout without a shader or without a block size.");

  RUNTIME_EX_ASSERT(static_cast<int32_t>(blockByteSize) <= maxUniformBlockSize,
                    "Block size of " + std::to_string(blockByteSize) +
                        " bytes exceeds the maximum size of " +
                        std::to_string(maxUniformBlockSize) + " bytes.");
}

GLShaderBlockLayout::~GLShaderBlockLayout() {}

bool GLShaderBlockLayout::operator==(const GLShaderBlockLayout& layout) const {
  bool checkAttrs = (getLayoutType() == layout.getLayoutType() &&
                     getNumBytesInBlock() == layout.getNumBytesInBlock() &&
                     numAttributes() == layout.numAttributes());

  if (checkAttrs) {
    for (int i = 0; i < numAttributes(); ++i) {
      if (operator[](i) != layout[i]) {
        return false;
      }
    }
    return true;
  }
  return false;
}

bool GLShaderBlockLayout::operator!=(const GLShaderBlockLayout& layout) const {
  return !operator==(layout);
}

void GLShaderBlockLayout::beginAddingAttrs() {
  // TODO(croot): should we warn the user that attrs will be cleared (if there are any)
  if (_addingAttrs) {
    return;
  }

  _attrMap.clear();
  _addingAttrs = true;
}

void GLShaderBlockLayout::endAddingAttrs() {
  if (_bufferType == BufferType::kUniformBuffer &&
      _layoutType == ShaderBlockLayoutType::kStd140) {
    static const uint64_t byteAlignment = 4 * sizeof(float);
    uint64_t offset;
    if ((offset = _itemByteSize % byteAlignment) != 0) {
      // TODO(croot) - this shouldn't happen here. The re-alignment
      // should be done per attr and needs to match the offset that
      // would result from a glGetActiveUniformsiv(programId, 1, &attrIdx,
      // GL_UNIFORM_OFFSET, &attrOffset) call. Would adding dummy attrs in such a case
      // make sense? If so, here's some code that would do that.
      //
      // auto bytesLeft = byteAlignment - offset;
      // RUNTIME_EX_ASSERT(bytesLeft % 4 == 0,
      //                   "Cannot re-align GLShaderBlockLayout. There are currently " +
      //                   std::to_string(_itemByteSize) +
      //                       " bytes in the layout and " + std::to_string(bytesLeft) +
      //                       " bytes are needed to re-align, but the bytes left need to
      //                       be a multiple of 4.");
      // static const std::string dummyPrefix = "_blocklayout_dummy";
      // for (size_t i = 0; i < bytesLeft / 4; ++i) {
      //   this->addAttribute<float>(dummyPrefix + std::to_string(i));
      // }

      _itemByteSize += byteAlignment - offset;
    }
  }

  _addingAttrs = false;
}

void GLShaderBlockLayout::addAttribute(const std::string& attrName,
                                       const BufferAttrType type) {
  CHECK(_addingAttrs)
      << "Please call the \"beginAddingAttrs()\" method before adding attributes.";
  RUNTIME_EX_ASSERT(_layoutType == ShaderBlockLayoutType::kStd140 ||
                        _layoutType == ShaderBlockLayoutType::kStd430,
                    "Cannot add attribute " + attrName +
                        ". Attributes can only be added to a std140 or std430 shader "
                        "block layout via this public interface.");

  RUNTIME_EX_ASSERT(!hasAttribute(attrName) && attrName.length(),
                    "GLShaderBlockLayout::addAttribute(): attribute " + attrName +
                        " already exists in the layout.");

  int enumVal = static_cast<int>(type);
  BaseTypeGL* typeGL = attrTypeInfo[enumVal].get();

  // TODO(croot): there's a lot to do to make this fully functional,
  // i.e. supporting matrices and structs, and arrays of all types
  // Starting with the basics.
  uint64_t dataSz = 0;
  int numComponents = 0;
  switch (type) {
    case BufferAttrType::kUint:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kUint>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kUint>::num_components;
      break;
    case BufferAttrType::kVec2ui:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kVec2ui>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kVec2ui>::num_components;
      break;
    case BufferAttrType::kVec3ui:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kVec3ui>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kVec3ui>::num_components;
      break;
    case BufferAttrType::kVec4ui:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kVec4ui>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kVec4ui>::num_components;
      break;
    case BufferAttrType::kInt:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kInt>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kInt>::num_components;
      break;
    case BufferAttrType::kVec2i:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kVec2i>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kVec2i>::num_components;
      break;
    case BufferAttrType::kVec3i:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kVec3i>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kVec3i>::num_components;
      break;
    case BufferAttrType::kVec4i:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kVec4i>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kVec4i>::num_components;
      break;
    case BufferAttrType::kFloat:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kFloat>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kFloat>::num_components;
      break;
    case BufferAttrType::kVec2f:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kVec2f>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kVec2f>::num_components;
      break;
    case BufferAttrType::kVec3f:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kVec3f>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kVec3f>::num_components;
      break;
    case BufferAttrType::kVec4f:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kVec4f>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kVec4f>::num_components;
      break;
    case BufferAttrType::kDouble:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kDouble>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kDouble>::num_components;
      break;
    case BufferAttrType::kVec2d:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kVec2d>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kVec2d>::num_components;
      break;
    case BufferAttrType::kVec3d:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kVec3d>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kVec3d>::num_components;
      break;
    case BufferAttrType::kVec4d:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kVec4d>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kVec4d>::num_components;
      break;
    case BufferAttrType::kUint64:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kUint64>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kUint64>::num_components;
      break;
    case BufferAttrType::kVec2ui64:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kVec2ui64>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kVec2ui64>::num_components;
      break;
    case BufferAttrType::kVec3ui64:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kVec3ui64>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kVec3ui64>::num_components;
      break;
    case BufferAttrType::kVec4ui64:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kVec4ui64>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kVec4ui64>::num_components;
      break;
    case BufferAttrType::kInt64:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kInt64>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kInt64>::num_components;
      break;
    case BufferAttrType::kVec2i64:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kVec2i64>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kVec2i64>::num_components;
      break;
    case BufferAttrType::kVec3i64:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kVec3i64>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kVec3i64>::num_components;
      break;
    case BufferAttrType::kVec4i64:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kVec4i64>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kVec4i64>::num_components;
      break;
    case BufferAttrType::kMat3x2f:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kMat3x2f>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kMat3x2f>::num_components;
      break;
    case BufferAttrType::kMat3x2d:
      dataSz = sizeof(BufferAttrTypeSelector<BufferAttrType::kMat3x2d>::type);
      numComponents = BufferAttrTypeSelector<BufferAttrType::kMat3x2d>::num_components;
      break;
    case BufferAttrType::kCOUNT:
      CHECK(false);
  }

  const auto offset = _addDataFromSizeInternal(dataSz, numComponents);

  _attrMap.emplace_back(attrName, type, typeGL, -1, _itemByteSize);
  _itemByteSize += offset;
}

std::string GLShaderBlockLayout::buildShaderBlockCode(
    const std::string& blockName,
    const std::string& instanceName,
    ShaderBlockStorageQualifierType storageQualifierType) {
  CHECK(!_addingAttrs) << "Please call the endAddingAttrs() method before calling "
                          "methods requiring the all attributes to be added.";

  std::string rtn;

  if (storageQualifierType == ShaderBlockStorageQualifierType::kUniform) {
    // only std140 supported for these
    CHECK(_layoutType == ShaderBlockLayoutType::kStd140)
        << "UBOs only support std140 layout";

    rtn += "layout(std140) uniform " + blockName + " {\n";
    for (auto& attrInfo : _attrMap) {
      rtn += "  " + attrInfo.typeInfo->glslType() + " " + attrInfo.name + ";\n";
    }
    rtn += "}";

    if (instanceName.length()) {
      rtn += " " + instanceName + ";\n";
    } else {
      rtn += ";\n";
    }
  } else if (storageQualifierType == ShaderBlockStorageQualifierType::kBuffer) {
    // only std430 supported for these
    CHECK(_layoutType == ShaderBlockLayoutType::kStd430)
        << "SSBOs only support std430 layout";

    // also must have valid instance name
    CHECK_GT(instanceName.length(), 0u) << "SSBOs must have a valid instance name";

    rtn = "struct " + blockName + "Type {\n";
    for (auto& attrInfo : _attrMap) {
      rtn += "  " + attrInfo.typeInfo->glslType() + " " + attrInfo.name + ";\n";
    }
    rtn += "};\n";

    rtn += "layout(std430) buffer " + blockName + " {\n";
    rtn += "  " + blockName + "Type " + instanceName + "[];\n";
    rtn += "};";
  } else {
    CHECK(false) << "Unsupported ShaderBlockStorageQualifierType ("
                 << to_string(storageQualifierType) << ")";
  }

  return rtn;
}

uint64_t GLShaderBlockLayout::_addDataFromSizeInternal(const uint64_t datasz,
                                                       const uint32_t numcomponents) {
  uint64_t offset = 0;
  switch (_layoutType) {
    case ShaderBlockLayoutType::kStd140:
      // the rules for how memory is laid out for these types are defined
      // in section 7.6.2.2. (page 137) of the latest opengl spec:
      // https://www.opengl.org/registry/doc/glspec45.core.pdf#page=159

      if (numcomponents == 3) {
        offset = datasz * 4;
      } else {
        offset = datasz * numcomponents;
      }
      break;
    case ShaderBlockLayoutType::kStd430:
      // allow std430 for now
      // @TODO simon.eves verify packing! see above!
      if (numcomponents == 3) {
        offset = datasz * 4;
      } else {
        offset = datasz * numcomponents;
      }
      break;
    default:
      break;
  }
  return offset;
}

void GLShaderBlockLayout::bindToShader(const Shader& activeShader,
                                       const uint64_t usedBytes,
                                       const uint64_t offsetBytes,
                                       const std::string& attr,
                                       const std::string& shaderAttr,
                                       const uint32_t numInstancesPerAttr) const {
  THROW_RUNTIME_EX(
      "A GLShaderBlockLayout cannot be bound to a shader. It is instead defined by a "
      "shader via a shader storage "
      "block.")
}

void GLShaderBlockLayout::_initNumAlignmentBytes() {
  if (uniformBufferOffsetAlignment < 0) {
    MAPD_CHECK_GL_ERROR(
        glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &uniformBufferOffsetAlignment));
    MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT,
                                      &shaderStorageBufferOffsetAlignment));
    CHECK(uniformBufferOffsetAlignment > 0);
    CHECK(shaderStorageBufferOffsetAlignment > 0);
  }
}

void GLShaderBlockLayout::_initMaxBlockSize() {
  if (maxUniformBlockSize < 0) {
    MAPD_CHECK_GL_ERROR(glGetIntegerv(GL_MAX_UNIFORM_BLOCK_SIZE, &maxUniformBlockSize));
    MAPD_CHECK_GL_ERROR(
        glGetIntegerv(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &maxShaderStorageBlockSize));
  }
}

uint64_t GLShaderBlockLayout::getUniformBufferAlignmentBytes() {
  // TODO(croot): if this is called outside of this class, should I throw
  // a runtime error if the alignment bytes is un-initialized instead? This
  // would force that a GLShaderBlockLayout be defined first, which means
  // a context would be defined.
  _initNumAlignmentBytes();
  return uniformBufferOffsetAlignment;
}

uint64_t GLShaderBlockLayout::getShaderStorageBufferAlignmentBytes() {
  // TODO(croot): if this is called outside of this class, should I throw
  // a runtime error if the alignment bytes is un-initialized instead? This
  // would force that a GLShaderBlockLayout be defined first, which means
  // a context would be defined.
  _initNumAlignmentBytes();
  return shaderStorageBufferOffsetAlignment;
}

}  // namespace GL
}  // namespace GfxDriver
