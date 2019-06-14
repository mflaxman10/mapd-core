#include "GLBufferLayout.h"
#include "GLShader.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

// clang-format off
static void initAttrTypes(
    std::array<TypeGLUqPtr, static_cast<uint32_t>(BufferAttrType::kCOUNT)>& attrTypeInfo) {
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kUint)].reset(new TypeGL<uint32_t, 1>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kVec2ui)].reset(new TypeGL<uint32_t, 2>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kVec3ui)].reset(new TypeGL<uint32_t, 3>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kVec4ui)].reset(new TypeGL<uint32_t, 4>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kInt)].reset(new TypeGL<int32_t, 1>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kVec2i)].reset(new TypeGL<int32_t, 2>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kVec3i)].reset(new TypeGL<int32_t, 3>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kVec4i)].reset(new TypeGL<int32_t, 4>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kFloat)].reset(new TypeGL<float, 1>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kVec2f)].reset(new TypeGL<float, 2>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kVec3f)].reset(new TypeGL<float, 3>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kVec4f)].reset(new TypeGL<float, 4>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kDouble)].reset(new TypeGL<double, 1>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kVec2d)].reset(new TypeGL<double, 2>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kVec3d)].reset(new TypeGL<double, 3>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kVec4d)].reset(new TypeGL<double, 4>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kUint64)].reset(new TypeGL<uint64_t, 1>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kVec2ui64)].reset(new TypeGL<uint64_t, 2>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kVec3ui64)].reset(new TypeGL<uint64_t, 3>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kVec4ui64)].reset(new TypeGL<uint64_t, 4>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kInt64)].reset(new TypeGL<int64_t, 1>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kVec2i64)].reset(new TypeGL<int64_t, 2>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kVec3i64)].reset(new TypeGL<int64_t, 3>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kVec4i64)].reset(new TypeGL<int64_t, 4>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kMat3x2f)].reset(new TypeGL<float, 6>());
  attrTypeInfo[static_cast<uint32_t>(BufferAttrType::kMat3x2d)].reset(new TypeGL<double, 6>());
};
// clang-format on

std::array<TypeGLUqPtr, static_cast<uint32_t>(BufferAttrType::kCOUNT)>
    GLBaseBufferLayout::attrTypeInfo;

void GLBaseBufferLayout::initializeAttributeTypes() {
  if (attrTypeInfo.size() && !attrTypeInfo[0]) {
    initAttrTypes(attrTypeInfo);
  }
}

BufferAttrType GLBaseBufferLayout::getBufferAttrType(const uint32_t a,
                                                     const uint32_t numComponents) {
  RUNTIME_EX_ASSERT(numComponents == 1,
                    "Only 1 component of uint32_ts are currently supported.");

  return BufferAttrType::kUint;
}

BufferAttrType GLBaseBufferLayout::getBufferAttrType(const int32_t a,
                                                     const uint32_t numComponents) {
  switch (numComponents) {
    case 1:
      return BufferAttrType::kInt;
    case 2:
      return BufferAttrType::kVec2i;
    case 3:
      return BufferAttrType::kVec3i;
    case 4:
      return BufferAttrType::kVec4i;
    default:
      THROW_RUNTIME_EX("Invalid number of components " + std::to_string(numComponents) +
                       ". Need 1-4 components.");
  }

  return BufferAttrType::kInt;
}

BufferAttrType GLBaseBufferLayout::getBufferAttrType(const float a,
                                                     const uint32_t numComponents) {
  switch (numComponents) {
    case 1:
      return BufferAttrType::kFloat;
    case 2:
      return BufferAttrType::kVec2f;
    case 3:
      return BufferAttrType::kVec3f;
    case 4:
      return BufferAttrType::kVec4f;
    case 6:
      return BufferAttrType::kMat3x2f;
    default:
      THROW_RUNTIME_EX("Invalid number of components " + std::to_string(numComponents) +
                       ". Need 1-4 or 6 components.");
  }

  return BufferAttrType::kFloat;
}

BufferAttrType GLBaseBufferLayout::getBufferAttrType(const double a,
                                                     const uint32_t numComponents) {
  switch (numComponents) {
    case 1:
      return BufferAttrType::kDouble;
    case 2:
      return BufferAttrType::kVec2d;
    case 3:
      return BufferAttrType::kVec3d;
    case 4:
      return BufferAttrType::kVec4d;
    case 6:
      return BufferAttrType::kMat3x2d;
    default:
      THROW_RUNTIME_EX("Invalid number of components " + std::to_string(numComponents) +
                       ". Need 1-4 or 6 components.");
  }

  return BufferAttrType::kDouble;
}

BufferAttrType GLBaseBufferLayout::getBufferAttrType(const uint64_t a,
                                                     const uint32_t numComponents) {
  switch (numComponents) {
    case 1:
      return BufferAttrType::kUint64;
    case 2:
      return BufferAttrType::kVec2ui64;
    case 3:
      return BufferAttrType::kVec3ui64;
    case 4:
      return BufferAttrType::kVec4ui64;
    default:
      THROW_RUNTIME_EX("Invalid number of components " + std::to_string(numComponents) +
                       ". Need 1-4 components.");
  }

  return BufferAttrType::kUint64;
}

BufferAttrType GLBaseBufferLayout::getBufferAttrType(const int64_t a,
                                                     const uint32_t numComponents) {
  switch (numComponents) {
    case 1:
      return BufferAttrType::kInt64;
    case 2:
      return BufferAttrType::kVec2i64;
    case 3:
      return BufferAttrType::kVec3i64;
    case 4:
      return BufferAttrType::kVec4i64;
    default:
      THROW_RUNTIME_EX("Invalid number of components " + std::to_string(numComponents) +
                       ". Need 1-4 components.");
  }

  return BufferAttrType::kInt64;
}

GLBaseBufferLayout::GLBaseBufferLayout(const GLBaseBufferLayout& layout)
    : _layoutType(layout._layoutType)
    , _attrMap(layout._attrMap)
    , _itemByteSize(layout._itemByteSize) {}

GLBaseBufferLayout::GLBaseBufferLayout(BufferLayoutType layoutType)
    : _layoutType(layoutType), _itemByteSize(0) {
  RUNTIME_EX_ASSERT(attrTypeInfo.size() && attrTypeInfo[0],
                    "GLBaseBufferLayout::initializeAttributeTypes() must be called "
                    "before attempting to create a GLBaseBufferLayout");
}

bool GLBaseBufferLayout::hasAttribute(const std::string& attrName) const {
  const BufferAttrMap_by_name& nameLookup = _attrMap.get<name>();
  return (nameLookup.find(attrName) != nameLookup.end());
}

TypeGLShPtr GLBaseBufferLayout::getAttributeTypeGL(const std::string& attrName) const {
  const BufferAttrMap_by_name& nameLookup = _attrMap.get<name>();
  BufferAttrMap_by_name::iterator itr;

  RUNTIME_EX_ASSERT((itr = nameLookup.find(attrName)) != nameLookup.end(),
                    "GLBaseBufferLayout::getAttributeTypeGL(): attribute " + attrName +
                        " does not exist in layout.");

  return itr->typeInfo->clone();
}

BufferAttrType GLBaseBufferLayout::getAttributeType(const std::string& attrName) const {
  // TODO(croot): consolidate this code and the one in getAttributeTypeGL()
  // into a single getBufferAttrInfo func or something.
  const BufferAttrMap_by_name& nameLookup = _attrMap.get<name>();
  BufferAttrMap_by_name::iterator itr;

  RUNTIME_EX_ASSERT((itr = nameLookup.find(attrName)) != nameLookup.end(),
                    "GLBaseBufferLayout::getAttributeType(): attribute \"" + attrName +
                        "\" does not exist in layout.");

  return itr->type;
}

const GLBufferAttrInfo& GLBaseBufferLayout::getAttributeInfo(
    const std::string& attrName) const {
  // TODO(croot): consolidate this code with those in the above two functions
  // into a single getBufferAttrInfo func or something.
  const BufferAttrMap_by_name& nameLookup = _attrMap.get<name>();
  BufferAttrMap_by_name::iterator itr;

  RUNTIME_EX_ASSERT((itr = nameLookup.find(attrName)) != nameLookup.end(),
                    "GLBaseBufferLayout::getAttributeInfo(): attribute " + attrName +
                        " does not exist in layout.");

  return *itr;
}

int32_t GLBaseBufferLayout::getAttributeByteOffset(const std::string& attrName) const {
  return getAttributeInfo(attrName).offset;
}

bool GLBaseBufferLayout::operator==(const GLBaseBufferLayout& layoutPtr) const {
  if (_layoutType != layoutPtr._layoutType) {
    return false;
  }

  if (_attrMap.size() != layoutPtr._attrMap.size()) {
    return false;
  }

  for (size_t i = 0; i < _attrMap.size(); ++i) {
    if (_attrMap[i] != layoutPtr._attrMap[i]) {
      return false;
    }
  }
  return true;
}

const GLBufferAttrInfo& GLBaseBufferLayout::operator[](const uint32_t i) const {
  RUNTIME_EX_ASSERT(
      i < _attrMap.size(),
      "GLBaseBufferLayout::operator[]: cannot retrieve attribute info at index: " +
          std::to_string(i) + ". The layout only has " + std::to_string(_attrMap.size()) +
          " attributes.");

  return _attrMap[i];
}

void GLCustomBufferLayout::addAttribute(const std::string& attrName,
                                        BufferAttrType type,
                                        uint64_t stride,
                                        uint64_t offset) {
  RUNTIME_EX_ASSERT(!hasAttribute(attrName) && attrName.length(),
                    "GLCustomBufferLayout::addAttribute(): attribute " + attrName +
                        " already exists in the layout.");
  _attrMap.emplace_back(
      attrName, type, attrTypeInfo[static_cast<uint32_t>(type)].get(), stride, offset);

  int32_t enumVal = static_cast<int32_t>(type);
  _itemByteSize += attrTypeInfo[enumVal]->numBytes();
}

void GLInterleavedBufferLayout::addAttribute(const std::string& attrName,
                                             const BufferAttrType type) {
  RUNTIME_EX_ASSERT(!hasAttribute(attrName) && attrName.length(),
                    "GLInterleavedBufferLayout::addAttribute(): attribute " + attrName +
                        " already exists in the layout.");

  // TODO(croot), set the stride of all currently existing attrs, or leave
  // that for when the layout is bound to the renderer/shader/VAO

  int32_t enumVal = static_cast<int32_t>(type);
  _attrMap.emplace_back(attrName, type, attrTypeInfo[enumVal].get(), -1, _itemByteSize);

  _itemByteSize += attrTypeInfo[enumVal]->numBytes();
}

void GLInterleavedBufferLayout::bindToShader(GLShader* activeShader,
                                             const uint64_t usedBytes,
                                             const uint64_t offsetBytes,
                                             const std::string& attr,
                                             const std::string& shaderAttr,
                                             const uint32_t numInstancesForAttr) const {
  GLuint attrLoc;
  BaseTypeGL* attrPtr;

  if (!attr.length()) {
    BufferAttrMap::iterator itr;
    for (itr = _attrMap.begin(); itr != _attrMap.end(); ++itr) {
      attrLoc = activeShader->getVertexAttributeLocation(itr->name);
      attrPtr = itr->typeInfo;
      attrPtr->bind(attrLoc, _itemByteSize, offsetBytes + itr->offset);
      if (numInstancesForAttr) {
        MAPD_CHECK_GL_ERROR(glVertexAttribDivisor(attrLoc, numInstancesForAttr));
      }
    }
  } else {
    const BufferAttrMap_by_name& nameLookup = _attrMap.get<name>();
    BufferAttrMap_by_name::iterator itr;

    RUNTIME_EX_ASSERT((itr = nameLookup.find(attr)) != nameLookup.end(),
                      "GLInterleavedBufferLayout::bindToShader(): attribute " + attr +
                          " does not exist in layout.");
    attrLoc = activeShader->getVertexAttributeLocation(shaderAttr.length() ? shaderAttr
                                                                           : itr->name);
    attrPtr = itr->typeInfo;
    attrPtr->bind(attrLoc, _itemByteSize, offsetBytes + itr->offset);

    if (numInstancesForAttr) {
      MAPD_CHECK_GL_ERROR(glVertexAttribDivisor(attrLoc, numInstancesForAttr));
    }
  }
}

void GLSequentialBufferLayout::addAttribute(const std::string& attrName,
                                            BufferAttrType type) {
  RUNTIME_EX_ASSERT(!hasAttribute(attrName) && attrName.length(),
                    "GLSequentialBufferLayout::addAttribute(): attribute " + attrName +
                        " already exists in the layout.");

  uint32_t enumVal = static_cast<uint32_t>(type);
  _attrMap.emplace_back(
      attrName, type, attrTypeInfo[enumVal].get(), attrTypeInfo[enumVal]->numBytes(), -1);

  _itemByteSize += attrTypeInfo[enumVal]->numBytes();
}

void GLSequentialBufferLayout::bindToShader(GLShader* activeShader,
                                            const uint64_t usedBytes,
                                            const uint64_t offsetBytes,
                                            const std::string& attr,
                                            const std::string& shaderAttr,
                                            const uint32_t numInstancesForAttr) const {
  GLuint attrLoc;
  BaseTypeGL* attrPtr;
  uint64_t offset = offsetBytes;
  auto numVerts = usedBytes / _itemByteSize;

  BufferAttrMap::iterator itr;

  if (!attr.length()) {
    for (itr = _attrMap.begin(); itr != _attrMap.end(); ++itr) {
      attrLoc = activeShader->getVertexAttributeLocation(itr->name);
      attrPtr = itr->typeInfo;
      attrPtr->bind(attrLoc, itr->stride, offset);
      MAPD_CHECK_GL_ERROR(glEnableVertexAttribArray(attrLoc));

      if (numInstancesForAttr) {
        MAPD_CHECK_GL_ERROR(glVertexAttribDivisor(attrLoc, numInstancesForAttr));
      }

      offset += attrPtr->numBytes() * numVerts;
    }
  } else {
    RUNTIME_EX_ASSERT(hasAttribute(attr),
                      "GLSequentialBufferLayout::bindToRenderer(): attribute " + attr +
                          " doesn't exist in layout.");

    for (itr = _attrMap.begin(); itr != _attrMap.end(); ++itr) {
      attrPtr = itr->typeInfo;

      if (itr->name == attr) {
        attrLoc = activeShader->getVertexAttributeLocation(
            shaderAttr.length() ? shaderAttr : itr->name);
        attrPtr->bind(attrLoc, itr->stride, offset);
        MAPD_CHECK_GL_ERROR(glEnableVertexAttribArray(attrLoc));

        if (numInstancesForAttr) {
          MAPD_CHECK_GL_ERROR(glVertexAttribDivisor(attrLoc, numInstancesForAttr));
        }
        break;
      }

      offset += attrPtr->numBytes() * numVerts;
    }
  }
}

}  // namespace GL
}  // namespace GfxDriver
