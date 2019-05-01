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
GLShaderBlockLayout::GLShaderBlockLayout(GLBufferType bufferType,
                                         ShaderBlockLayoutType layoutType)
    : GLBaseBufferLayout(GLBufferLayoutType::INTERLEAVED)
    , _bufferType(bufferType)
    , _layoutType(layoutType)
    , _addingAttrs(false) {
  if (bufferType == GLBufferType::SHADER_STORAGE_BUFFER) {
    CHECK(layoutType == ShaderBlockLayoutType::STD430);
  } else {
    CHECK(layoutType != ShaderBlockLayoutType::STD430);
  }
  _itemByteSize = 0;
}

GLShaderBlockLayout::GLShaderBlockLayout(GLBufferType bufferType,
                                         ShaderBlockLayoutType layoutType,
                                         const GLShaderShPtr& shaderPtr,
                                         uint64_t blockByteSize)
    : GLBaseBufferLayout(GLBufferLayoutType::INTERLEAVED)
    , _bufferType(bufferType)
    , _layoutType(layoutType)
    , _shaderPtr(shaderPtr)
    , _addingAttrs(false) {
  _initNumAlignmentBytes();
  _initMaxBlockSize();

  if (bufferType == GLBufferType::SHADER_STORAGE_BUFFER) {
    CHECK(layoutType == ShaderBlockLayoutType::STD430);
  } else {
    CHECK(layoutType != ShaderBlockLayoutType::STD430);
  }

  RUNTIME_EX_ASSERT(
      shaderPtr != nullptr && blockByteSize > 0,
      "Cannot create a GLShaderBlockLayout without a shader or without a block size.");

  RUNTIME_EX_ASSERT(static_cast<int32_t>(blockByteSize) <= maxUniformBlockSize,
                    "Block size of " + std::to_string(blockByteSize) +
                        " bytes exceeds the maximum size of " +
                        std::to_string(maxUniformBlockSize) + " bytes.");

  if (layoutType == ShaderBlockLayoutType::PACKED ||
      layoutType == ShaderBlockLayoutType::SHARED) {
    _itemByteSize = blockByteSize;
  }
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
  if (_bufferType == GLBufferType::UNIFORM_BUFFER &&
      _layoutType == ShaderBlockLayoutType::STD140) {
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
                                       const GLBufferAttrType type) {
  CHECK(_addingAttrs)
      << "Please call the \"beginAddingAttrs()\" method before adding attributes.";
  RUNTIME_EX_ASSERT(_layoutType == ShaderBlockLayoutType::STD140 ||
                        _layoutType == ShaderBlockLayoutType::STD430,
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
    case GLBufferAttrType::UINT:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::UINT>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::UINT>::numComponents;
      break;
    case GLBufferAttrType::VEC2UI:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::VEC2UI>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::VEC2UI>::numComponents;
      break;
    case GLBufferAttrType::VEC3UI:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::VEC3UI>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::VEC3UI>::numComponents;
      break;
    case GLBufferAttrType::VEC4UI:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::VEC4UI>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::VEC4UI>::numComponents;
      break;
    case GLBufferAttrType::INT:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::INT>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::INT>::numComponents;
      break;
    case GLBufferAttrType::VEC2I:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::VEC2I>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::VEC2I>::numComponents;
      break;
    case GLBufferAttrType::VEC3I:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::VEC3I>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::VEC3I>::numComponents;
      break;
    case GLBufferAttrType::VEC4I:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::VEC4I>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::VEC4I>::numComponents;
      break;
    case GLBufferAttrType::FLOAT:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::FLOAT>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::FLOAT>::numComponents;
      break;
    case GLBufferAttrType::VEC2F:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::VEC2F>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::VEC2F>::numComponents;
      break;
    case GLBufferAttrType::VEC3F:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::VEC3F>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::VEC3F>::numComponents;
      break;
    case GLBufferAttrType::VEC4F:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::VEC4F>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::VEC4F>::numComponents;
      break;
    case GLBufferAttrType::DOUBLE:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::DOUBLE>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::DOUBLE>::numComponents;
      break;
    case GLBufferAttrType::VEC2D:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::VEC2D>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::VEC2D>::numComponents;
      break;
    case GLBufferAttrType::VEC3D:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::VEC3D>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::VEC3D>::numComponents;
      break;
    case GLBufferAttrType::VEC4D:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::VEC4D>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::VEC4D>::numComponents;
      break;
    case GLBufferAttrType::UINT64:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::UINT64>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::UINT64>::numComponents;
      break;
    case GLBufferAttrType::VEC2UI64:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::VEC2UI64>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::VEC2UI64>::numComponents;
      break;
    case GLBufferAttrType::VEC3UI64:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::VEC3UI64>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::VEC3UI64>::numComponents;
      break;
    case GLBufferAttrType::VEC4UI64:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::VEC4UI64>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::VEC4UI64>::numComponents;
      break;
    case GLBufferAttrType::INT64:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::INT64>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::INT64>::numComponents;
      break;
    case GLBufferAttrType::VEC2I64:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::VEC2I64>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::VEC2I64>::numComponents;
      break;
    case GLBufferAttrType::VEC3I64:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::VEC3I64>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::VEC3I64>::numComponents;
      break;
    case GLBufferAttrType::VEC4I64:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::VEC4I64>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::VEC4I64>::numComponents;
      break;
    case GLBufferAttrType::MAT3x2F:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::MAT3x2F>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::MAT3x2F>::numComponents;
      break;
    case GLBufferAttrType::MAT3x2D:
      dataSz = sizeof(GLBufferAttrTypeSelector<GLBufferAttrType::MAT3x2D>::type);
      numComponents = GLBufferAttrTypeSelector<GLBufferAttrType::MAT3x2D>::numComponents;
      break;
    case GLBufferAttrType::MAX_GL_BUFFER_ATTR_TYPE:
      CHECK(false);
  }

  const auto offset = _addDataFromSizeInternal(dataSz, numComponents);

  _attrMap.emplace_back(attrName, type, typeGL, -1, _itemByteSize);
  _itemByteSize += offset;
}

std::string GLShaderBlockLayout::buildShaderBlockCode(const std::string& blockName,
                                                      const std::string& instanceName,
                                                      StorageQualifier storageQualifier) {
  CHECK(!_addingAttrs) << "Please call the endAddingAttrs() method before calling "
                          "methods requiring the all attributes to be added.";

  std::string rtn;

  if (storageQualifier == StorageQualifier::UNIFORM) {
    // TODO(croot) what about other layout/binding/location rules?
    switch (_layoutType) {
      case ShaderBlockLayoutType::PACKED:
        rtn += "layout(packed) ";
        break;
      case ShaderBlockLayoutType::SHARED:
        rtn += "layout(shared) ";
        break;
      case ShaderBlockLayoutType::STD140:
        rtn += "layout(std140) ";
        break;
      case ShaderBlockLayoutType::STD430:
        rtn += "layout(std430) ";
        break;
    }

    rtn += "uniform " + blockName + " {\n";
    for (auto& attrInfo : _attrMap) {
      rtn += "  " + attrInfo.typeInfo->glslType() + " " + attrInfo.name + ";\n";
    }
    rtn += "}";

    if (instanceName.length()) {
      rtn += " " + instanceName + ";\n";
    } else {
      rtn += ";\n";
    }
  } else if (storageQualifier == StorageQualifier::BUFFER) {
    // only std430 supported for these
    CHECK(_layoutType == ShaderBlockLayoutType::STD430)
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
    CHECK(false) << "Unknown Storage Qualifier (" << to_string(storageQualifier) << ")";
  }

  return rtn;
}

uint64_t GLShaderBlockLayout::_addDataFromSizeInternal(const uint64_t datasz,
                                                       const uint32_t numcomponents) {
  uint64_t offset = 0;
  switch (_layoutType) {
    case ShaderBlockLayoutType::STD140:
      // the rules for how memory is laid out for these types are defined
      // in section 7.6.2.2. (page 137) of the latest opengl spec:
      // https://www.opengl.org/registry/doc/glspec45.core.pdf#page=159

      if (numcomponents == 3) {
        offset = datasz * 4;
      } else {
        offset = datasz * numcomponents;
      }
      break;
    case ShaderBlockLayoutType::STD430:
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

void GLShaderBlockLayout::bindToShader(GLShader* activeShader,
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
