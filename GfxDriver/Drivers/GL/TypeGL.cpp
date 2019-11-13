#include "GfxDriver/Drivers/GL/TypeGL.h"

#include "Shared/Logger.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

BufferAttrType BaseTypeGL::baseType() const {
  switch (attr_type_) {
    case BufferAttrType::kUint:
    case BufferAttrType::kVec2ui:
    case BufferAttrType::kVec3ui:
    case BufferAttrType::kVec4ui:
      return BufferAttrType::kUint;
    case BufferAttrType::kInt:
    case BufferAttrType::kVec2i:
    case BufferAttrType::kVec3i:
    case BufferAttrType::kVec4i:
      return BufferAttrType::kInt;
    case BufferAttrType::kFloat:
    case BufferAttrType::kVec2f:
    case BufferAttrType::kVec3f:
    case BufferAttrType::kVec4f:
    case BufferAttrType::kMat3x2f:
      return BufferAttrType::kFloat;
    case BufferAttrType::kDouble:
    case BufferAttrType::kVec2d:
    case BufferAttrType::kVec3d:
    case BufferAttrType::kVec4d:
    case BufferAttrType::kMat3x2d:
      return BufferAttrType::kDouble;
    case BufferAttrType::kUint64:
    case BufferAttrType::kVec2ui64:
    case BufferAttrType::kVec3ui64:
    case BufferAttrType::kVec4ui64:
      return BufferAttrType::kUint64;
    case BufferAttrType::kInt64:
    case BufferAttrType::kVec2i64:
    case BufferAttrType::kVec3i64:
    case BufferAttrType::kVec4i64:
      return BufferAttrType::kInt64;
    default:
      CHECK(false) << "undefined attr type: " << static_cast<unsigned int>(attr_type_);
  }
  return BufferAttrType::kInt;
}

/*****************
 * UNSIGNED INT
 *****************/

template <>
TypeGL<uint32_t, 1>::TypeGL() : BaseTypeGL(BufferAttrType::kUint) {}

template <>
TypeGL<uint32_t, 2>::TypeGL() : BaseTypeGL(BufferAttrType::kVec2ui) {}

template <>
TypeGL<uint32_t, 3>::TypeGL() : BaseTypeGL(BufferAttrType::kVec3ui) {}

template <>
TypeGL<uint32_t, 4>::TypeGL() : BaseTypeGL(BufferAttrType::kVec4ui) {}

/*****************
 * INT
 *****************/

template <>
TypeGL<int32_t, 1>::TypeGL() : BaseTypeGL(BufferAttrType::kInt) {}

template <>
TypeGL<int32_t, 2>::TypeGL() : BaseTypeGL(BufferAttrType::kVec2i) {}

template <>
TypeGL<int32_t, 3>::TypeGL() : BaseTypeGL(BufferAttrType::kVec3i) {}

template <>
TypeGL<int32_t, 4>::TypeGL() : BaseTypeGL(BufferAttrType::kVec4i) {}

/*****************
 * FLOAT
 *****************/

template <>
TypeGL<float, 1>::TypeGL() : BaseTypeGL(BufferAttrType::kFloat) {}

template <>
TypeGL<float, 2>::TypeGL() : BaseTypeGL(BufferAttrType::kVec2f) {}

template <>
TypeGL<float, 3>::TypeGL() : BaseTypeGL(BufferAttrType::kVec3f) {}

template <>
TypeGL<float, 4>::TypeGL() : BaseTypeGL(BufferAttrType::kVec4f) {}

template <>
TypeGL<float, 6>::TypeGL() : BaseTypeGL(BufferAttrType::kMat3x2f) {}

/*****************
 * DOUBLE
 *****************/

template <>
TypeGL<double, 1>::TypeGL() : BaseTypeGL(BufferAttrType::kDouble) {}

template <>
TypeGL<double, 2>::TypeGL() : BaseTypeGL(BufferAttrType::kVec2d) {}

template <>
TypeGL<double, 3>::TypeGL() : BaseTypeGL(BufferAttrType::kVec3d) {}

template <>
TypeGL<double, 4>::TypeGL() : BaseTypeGL(BufferAttrType::kVec4d) {}

template <>
TypeGL<double, 6>::TypeGL() : BaseTypeGL(BufferAttrType::kMat3x2d) {}

/*****************
 * UINT64
 *****************/

template <>
TypeGL<uint64_t, 1>::TypeGL() : BaseTypeGL(BufferAttrType::kUint64) {}

template <>
TypeGL<uint64_t, 2>::TypeGL() : BaseTypeGL(BufferAttrType::kVec2ui64) {}

template <>
TypeGL<uint64_t, 3>::TypeGL() : BaseTypeGL(BufferAttrType::kVec3ui64) {}

template <>
TypeGL<uint64_t, 4>::TypeGL() : BaseTypeGL(BufferAttrType::kVec4ui64) {}

/*****************
 * INT64
 *****************/

template <>
TypeGL<int64_t, 1>::TypeGL() : BaseTypeGL(BufferAttrType::kInt64) {}

template <>
TypeGL<int64_t, 2>::TypeGL() : BaseTypeGL(BufferAttrType::kVec2i64) {}

template <>
TypeGL<int64_t, 3>::TypeGL() : BaseTypeGL(BufferAttrType::kVec3i64) {}

template <>
TypeGL<int64_t, 4>::TypeGL() : BaseTypeGL(BufferAttrType::kVec4i64) {}

}  // namespace GL
}  // namespace GfxDriver
