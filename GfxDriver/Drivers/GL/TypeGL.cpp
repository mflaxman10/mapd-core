#include "TypeGL.h"
#include "MapDGL.h"

#include "../../RenderError.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

std::string gl_type_to_string(const GLenum glType) {
  switch (glType) {
    case GL_BOOL:
      return "GL_BOOL";
    case GL_BOOL_VEC2:
      return "GL_BOOL_VEC2";
    case GL_BOOL_VEC3:
      return "GL_BOOL_VEC3";
    case GL_BOOL_VEC4:
      return "GL_BOOL_VEC4";
    case GL_INT:
      return "GL_INT";
    case GL_INT_VEC2:
      return "GL_INT_VEC2";
    case GL_INT_VEC3:
      return "GL_INT_VEC3";
    case GL_INT_VEC4:
      return "GL_INT_VEC4";
    case GL_FLOAT:
      return "GL_FLOAT";
    case GL_FLOAT_VEC2:
      return "GL_FLOAT_VEC2";
    case GL_FLOAT_VEC3:
      return "GL_FLOAT_VEC3";
    case GL_FLOAT_VEC4:
      return "GL_FLOAT_VEC4";
    case GL_DOUBLE:
      return "GL_DOUBLE";
    case GL_DOUBLE_VEC2:
      return "GL_DOUBLE_VEC2";
    case GL_DOUBLE_VEC3:
      return "GL_DOUBLE_VEC3";
    case GL_DOUBLE_VEC4:
      return "GL_DOUBLE_VEC4";
    case GL_UNSIGNED_INT:
      return "GL_UNSIGNED_INT";
    case GL_UNSIGNED_INT_VEC2:
      return "GL_UNSIGNED_INT_VEC2";
    case GL_UNSIGNED_INT_VEC3:
      return "GL_UNSIGNED_INT_VEC3";
    case GL_UNSIGNED_INT_VEC4:
      return "GL_UNSIGNED_INT_VEC4";
    case GL_UNSIGNED_INT64_NV:
      return "GL_UNSIGNED_INT64_NV";
    case GL_UNSIGNED_INT64_VEC2_NV:
      return "GL_UNSIGNED_INT64_VEC2_NV";
    case GL_UNSIGNED_INT64_VEC3_NV:
      return "GL_UNSIGNED_INT64_VEC3_NV";
    case GL_UNSIGNED_INT64_VEC4_NV:
      return "GL_UNSIGNED_INT64_VEC4_NV";
    case GL_INT64_NV:
      return "GL_INT64_NV";
    case GL_INT64_VEC2_NV:
      return "GL_INT64_VEC2_NV";
    case GL_INT64_VEC3_NV:
      return "GL_INT64_VEC3_NV";
    case GL_INT64_VEC4_NV:
      return "GL_INT64_VEC4_NV";
    default:
      return "undefined gl type: " + std::to_string(static_cast<unsigned int>(glType));
  }

  return "undefined gl type: " + std::to_string(static_cast<unsigned int>(glType));
}

std::string BaseTypeGL::glslType() const {
  if (_useAsFloat) {
    auto numComps = numComponents();
    if (numComps == 1) {
      return "float";
    } else {
      return "vec" + std::to_string(numComps);
    }
  }
  return _glslType;
}

void BaseTypeGL::bind(const gl::GLuint shaderAttrLoc,
                      const uint64_t stride,
                      const uint64_t offset) const {
  if (_useAsFloat) {
    MAPD_CHECK_GL_ERROR(glVertexAttribPointer(shaderAttrLoc,
                                              numComponents(),
                                              baseGLType(),
                                              (_normalize ? gl::GL_TRUE : gl::GL_FALSE),
                                              stride,
                                              BUFFER_OFFSET(offset)));
  } else {
    MAPD_CHECK_GL_ERROR(_getAltVertexAttribPointerFunc()(
        shaderAttrLoc, numComponents(), baseGLType(), stride, BUFFER_OFFSET(offset)));
  }
  MAPD_CHECK_GL_ERROR(glEnableVertexAttribArray(shaderAttrLoc));
}

template <>
TypeGLMiddleLayer<float>::TypeGLMiddleLayer(const GLenum baseGLType,
                                            const GLenum glslGLType,
                                            const std::string& glslType,
                                            const bool useAsFloat,
                                            const bool normalize)
    : BaseTypeGL(baseGLType, glslGLType, glslType, true, false) {}

template <>
TypeGLMiddleLayer<double>::VertexAttribPtrFunc
TypeGLMiddleLayer<double>::_getAltVertexAttribPointerFunc() const {
  return glVertexAttribLPointer;
}

template <>
TypeGLMiddleLayer<uint64_t>::VertexAttribPtrFunc
TypeGLMiddleLayer<uint64_t>::_getAltVertexAttribPointerFunc() const {
  if (_baseGLType == GL_UNSIGNED_INT64_NV) {
    return glVertexAttribLPointer;
  } else {
    return glVertexAttribIPointer;
  }
}

template <>
TypeGLMiddleLayer<int64_t>::VertexAttribPtrFunc
TypeGLMiddleLayer<int64_t>::_getAltVertexAttribPointerFunc() const {
  if (_baseGLType == GL_INT64_NV) {
    return glVertexAttribLPointer;
  } else {
    return glVertexAttribIPointer;
  }
}

/*****************
 * BOOL
 *****************/

template <>
TypeGL<bool, 1>::TypeGL(const bool useInt64)
    : TypeGLMiddleLayer<bool>(GL_BOOL, GL_BOOL, "bool") {}

template <>
TypeGL<bool, 2>::TypeGL(const bool useInt64)
    : TypeGLMiddleLayer<bool>(GL_BOOL, GL_BOOL_VEC2, "bvec2") {}

template <>
TypeGL<bool, 3>::TypeGL(const bool useInt64)
    : TypeGLMiddleLayer<bool>(GL_BOOL, GL_BOOL_VEC3, "bvec3") {}

template <>
TypeGL<bool, 4>::TypeGL(const bool useInt64)
    : TypeGLMiddleLayer<bool>(GL_BOOL, GL_BOOL_VEC4, "bvec4") {}

/*****************
 * UNSIGNED INT
 *****************/

template <>
TypeGL<uint32_t, 1>::TypeGL(const bool useInt64,
                            const bool useAsFloat,
                            const bool normalize)
    : TypeGLMiddleLayer<uint32_t>(GL_UNSIGNED_INT,
                                  GL_UNSIGNED_INT,
                                  "uint",
                                  useAsFloat,
                                  normalize) {}

template <>
TypeGL<uint32_t, 2>::TypeGL(const bool useInt64,
                            const bool useAsFloat,
                            const bool normalize)
    : TypeGLMiddleLayer<uint32_t>(GL_UNSIGNED_INT,
                                  GL_UNSIGNED_INT_VEC2,
                                  "uvec2",
                                  useAsFloat,
                                  normalize) {}

template <>
TypeGL<uint32_t, 3>::TypeGL(const bool useInt64,
                            const bool useAsFloat,
                            const bool normalize)
    : TypeGLMiddleLayer<uint32_t>(GL_UNSIGNED_INT,
                                  GL_UNSIGNED_INT_VEC3,
                                  "uvec3",
                                  useAsFloat,
                                  normalize) {}

template <>
TypeGL<uint32_t, 4>::TypeGL(const bool useInt64,
                            const bool useAsFloat,
                            const bool normalize)
    : TypeGLMiddleLayer<uint32_t>(GL_UNSIGNED_INT,
                                  GL_UNSIGNED_INT_VEC4,
                                  "uvec4",
                                  useAsFloat,
                                  normalize) {}

/*****************
 * INT
 *****************/

template <>
TypeGL<int32_t, 1>::TypeGL(const bool useInt64,
                           const bool useAsFloat,
                           const bool normalize)
    : TypeGLMiddleLayer<int32_t>(GL_INT, GL_INT, "int", useAsFloat, normalize) {}

template <>
TypeGL<int32_t, 2>::TypeGL(const bool useInt64,
                           const bool useAsFloat,
                           const bool normalize)
    : TypeGLMiddleLayer<int32_t>(GL_INT, GL_INT_VEC2, "ivec2", useAsFloat, normalize) {}

template <>
TypeGL<int32_t, 3>::TypeGL(const bool useInt64,
                           const bool useAsFloat,
                           const bool normalize)
    : TypeGLMiddleLayer<int32_t>(GL_INT, GL_INT_VEC3, "ivec3", useAsFloat, normalize) {}

template <>
TypeGL<int32_t, 4>::TypeGL(const bool useInt64,
                           const bool useAsFloat,
                           const bool normalize)
    : TypeGLMiddleLayer<int32_t>(GL_INT, GL_INT_VEC4, "ivec4", useAsFloat, normalize) {}

/*****************
 * FLOAT
 *****************/

template <>
TypeGL<float, 1>::TypeGL(const bool useInt64)
    : TypeGLMiddleLayer<float>(GL_FLOAT, GL_FLOAT, "float") {}

template <>
TypeGL<float, 2>::TypeGL(const bool useInt64)
    : TypeGLMiddleLayer<float>(GL_FLOAT, GL_FLOAT_VEC2, "vec2") {}

template <>
TypeGL<float, 3>::TypeGL(const bool useInt64)
    : TypeGLMiddleLayer<float>(GL_FLOAT, GL_FLOAT_VEC3, "vec3") {}

template <>
TypeGL<float, 4>::TypeGL(const bool useInt64)
    : TypeGLMiddleLayer<float>(GL_FLOAT, GL_FLOAT_VEC4, "vec4") {}

template <>
TypeGL<float, 6>::TypeGL(const bool useInt64)
    : TypeGLMiddleLayer<float>(GL_FLOAT, GL_FLOAT_MAT3x2, "mat3x2") {}

/*****************
 * DOUBLE
 *****************/

template <>
TypeGL<double, 1>::TypeGL(const bool useInt64,
                          const bool useAsFloat,
                          const bool normalize)
    : TypeGLMiddleLayer<double>(GL_DOUBLE, GL_DOUBLE, "double", useAsFloat, normalize) {}

template <>
TypeGL<double, 2>::TypeGL(const bool useInt64,
                          const bool useAsFloat,
                          const bool normalize)
    : TypeGLMiddleLayer<double>(GL_DOUBLE,
                                GL_DOUBLE_VEC2,
                                "dvec2",
                                useAsFloat,
                                normalize) {}

template <>
TypeGL<double, 3>::TypeGL(const bool useInt64,
                          const bool useAsFloat,
                          const bool normalize)
    : TypeGLMiddleLayer<double>(GL_DOUBLE,
                                GL_DOUBLE_VEC3,
                                "dvec3",
                                useAsFloat,
                                normalize) {}

template <>
TypeGL<double, 4>::TypeGL(const bool useInt64,
                          const bool useAsFloat,
                          const bool normalize)
    : TypeGLMiddleLayer<double>(GL_DOUBLE,
                                GL_DOUBLE_VEC4,
                                "dvec4",
                                useAsFloat,
                                normalize) {}

template <>
TypeGL<double, 6>::TypeGL(const bool useInt64,
                          const bool useAsFloat,
                          const bool normalize)
    : TypeGLMiddleLayer<double>(GL_DOUBLE,
                                GL_DOUBLE_MAT3x2,
                                "dmat3x2",
                                useAsFloat,
                                normalize) {}

/*****************
 * UINT64
 *****************/

template <>
TypeGL<uint64_t, 1>::TypeGL(const bool useInt64)
    : TypeGLMiddleLayer<uint64_t>(GL_UNSIGNED_INT, GL_UNSIGNED_INT, "uint") {
  if (useInt64) {
    _baseGLType = GL_UNSIGNED_INT64_NV;
    _glslGLType = GL_UNSIGNED_INT64_NV;
    _glslType = "uint64_t";
  }
}

template <>
TypeGL<uint64_t, 2>::TypeGL(const bool useInt64)
    : TypeGLMiddleLayer<uint64_t>(GL_UNSIGNED_INT, GL_UNSIGNED_INT_VEC2, "uvec2") {
  if (useInt64) {
    _baseGLType = GL_UNSIGNED_INT64_NV;
    _glslGLType = GL_UNSIGNED_INT64_VEC2_NV;
    _glslType = "u64vec2";
  }
}

template <>
TypeGL<uint64_t, 3>::TypeGL(const bool useInt64)
    : TypeGLMiddleLayer<uint64_t>(GL_UNSIGNED_INT, GL_UNSIGNED_INT_VEC3, "uvec3") {
  if (useInt64) {
    _baseGLType = GL_UNSIGNED_INT64_NV;
    _glslGLType = GL_UNSIGNED_INT64_VEC3_NV;
    _glslType = "u64vec3";
  }
}

template <>
TypeGL<uint64_t, 4>::TypeGL(const bool useInt64)
    : TypeGLMiddleLayer<uint64_t>(GL_UNSIGNED_INT, GL_UNSIGNED_INT_VEC4, "uvec4") {
  if (useInt64) {
    _baseGLType = GL_UNSIGNED_INT64_NV;
    _glslGLType = GL_UNSIGNED_INT64_VEC4_NV;
    _glslType = "u64vec4";
  }
}

/*****************
 * INT64
 *****************/

template <>
TypeGL<int64_t, 1>::TypeGL(const bool useInt64)
    : TypeGLMiddleLayer<int64_t>(GL_INT, GL_INT, "int") {
  if (useInt64) {
    _baseGLType = GL_INT64_NV;
    _glslGLType = GL_INT64_NV;
    _glslType = "int64_t";
  }
}

template <>
TypeGL<int64_t, 2>::TypeGL(const bool useInt64)
    : TypeGLMiddleLayer<int64_t>(GL_INT, GL_INT_VEC2, "ivec2") {
  if (useInt64) {
    _baseGLType = GL_INT64_NV;
    _glslGLType = GL_INT64_VEC2_NV;
    _glslType = "i64vec2";
  }
}

template <>
TypeGL<int64_t, 3>::TypeGL(const bool useInt64)
    : TypeGLMiddleLayer<int64_t>(GL_INT, GL_INT_VEC3, "ivec3") {
  if (useInt64) {
    _baseGLType = GL_INT64_NV;
    _glslGLType = GL_INT64_VEC3_NV;
    _glslType = "i64vec3";
  }
}

template <>
TypeGL<int64_t, 4>::TypeGL(const bool useInt64)
    : TypeGLMiddleLayer<int64_t>(GL_INT, GL_INT_VEC4, "ivec4") {
  if (useInt64) {
    _baseGLType = GL_INT64_NV;
    _glslGLType = GL_INT64_VEC4_NV;
    _glslType = "i64vec4";
  }
}

}  // namespace GL
}  // namespace GfxDriver
