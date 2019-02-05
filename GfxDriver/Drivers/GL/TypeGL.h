#ifndef GFXDRIVER_GL_TYPEGL_H_
#define GFXDRIVER_GL_TYPEGL_H_

#include <glbinding/gl/functions.h>

#include "MapDGL.h"
#include "Types.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <sstream>
#include <string>

namespace GfxDriver {
namespace GL {

std::string gl_type_to_string(const gl::GLenum glType);

struct BaseTypeGL {
  template <class T>
  struct is_convertible_to_float
      : std::integral_constant<bool,
                               std::is_same<int32_t, T>::value ||
                                   std::is_same<uint32_t, T>::value ||
                                   std::is_same<double, T>::value> {};

  virtual ~BaseTypeGL() {}

  virtual TypeGLShPtr clone() const = 0;

  virtual uint32_t numComponents() const = 0;
  virtual uint32_t numBytes() const = 0;
  virtual uint32_t numComponentBytes() const = 0;
  gl::GLenum baseGLType() const { return _baseGLType; }
  gl::GLenum glslGLType() const { return _glslGLType; }
  std::string glslType() const;

  void bind(const gl::GLuint shaderAttrLoc,
            const uint64_t stride,
            const uint64_t offset) const;

  inline friend bool operator==(const BaseTypeGL& lhs, const BaseTypeGL& rhs) {
    return (lhs.numComponents() == rhs.numComponents() &&
            lhs.numBytes() == rhs.numBytes() && lhs.baseGLType() == rhs.baseGLType());
  }

  inline friend bool operator!=(const BaseTypeGL& lhs, const BaseTypeGL& rhs) {
    return (lhs.numComponents() != rhs.numComponents() ||
            lhs.numBytes() != rhs.numBytes() || lhs.baseGLType() != rhs.baseGLType());
  }

  operator std::string() const {
    std::ostringstream s;
    s << "<GL type: " << gl_type_to_string(baseGLType())
      << ", Num components: " << numComponents() << ", Num bytes: " << numBytes() << ">";
    return s.str();
  }

 protected:
  typedef std::function<
      void(gl::GLuint, gl::GLint, gl::GLenum, gl::GLsizei, const gl::GLvoid*)>
      VertexAttribPtrFunc;

  gl::GLenum _baseGLType;
  gl::GLenum _glslGLType;
  std::string _glslType;

  bool _useAsFloat;  // when binding the attr type, this determines whether the attr
                     // will be bound as a float (via glVertexAttribPointer) or
                     // as another type (either glVertexAttribIPointer or
                     // glVertexAttribLPointer depending on the type).

  bool _normalize;  // if binding as a float, this determines whether the value when
                    // converted to a float should be normalized. If true, if the values
                    // is unsigned normalization results in a value from 0 to 1. If
                    // signed, then it results in a value from -1 to 1.

  BaseTypeGL(const gl::GLenum baseGLType,
             const gl::GLenum glslGLType,
             const std::string& glslType,
             const bool useAsFloat = false,
             const bool normalize = false)
      : _baseGLType(baseGLType)
      , _glslGLType(glslGLType)
      , _glslType(glslType)
      , _useAsFloat(useAsFloat)
      , _normalize(normalize) {}

  BaseTypeGL(const BaseTypeGL& baseTypeGL)
      : _baseGLType(baseTypeGL._baseGLType)
      , _glslGLType(baseTypeGL._glslGLType)
      , _glslType(baseTypeGL._glslType)
      , _useAsFloat(baseTypeGL._useAsFloat)
      , _normalize(baseTypeGL._normalize) {}

  void _setUseAsFloat(const bool useAsFloat, const bool normalize) {
    _useAsFloat = useAsFloat;
    _normalize = normalize;
  }

 private:
  virtual VertexAttribPtrFunc _getAltVertexAttribPointerFunc() const = 0;
};

template <typename T>
struct TypeGLMiddleLayer : BaseTypeGL {
  ~TypeGLMiddleLayer() override {}

 protected:
  TypeGLMiddleLayer(const gl::GLenum baseGLType,
                    const gl::GLenum glslGLType,
                    const std::string& glslType,
                    const bool useAsFloat = false,
                    const bool normalize = false)
      : BaseTypeGL(baseGLType, glslGLType, glslType, useAsFloat, normalize) {}

  TypeGLMiddleLayer(const TypeGLMiddleLayer<T>& typeGLMiddleLayer)
      : BaseTypeGL(typeGLMiddleLayer) {}

 private:
  VertexAttribPtrFunc _getAltVertexAttribPointerFunc() const final {
    return gl::glVertexAttribIPointer;
  }
};

template <>
TypeGLMiddleLayer<float>::TypeGLMiddleLayer(const gl::GLenum baseGLType,
                                            const gl::GLenum glslGLType,
                                            const std::string& glslType,
                                            const bool useAsFloat,
                                            const bool normalize);

template <>
TypeGLMiddleLayer<double>::VertexAttribPtrFunc
TypeGLMiddleLayer<double>::_getAltVertexAttribPointerFunc() const;

template <>
TypeGLMiddleLayer<uint64_t>::VertexAttribPtrFunc
TypeGLMiddleLayer<uint64_t>::_getAltVertexAttribPointerFunc() const;

template <>
TypeGLMiddleLayer<int64_t>::VertexAttribPtrFunc
TypeGLMiddleLayer<int64_t>::_getAltVertexAttribPointerFunc() const;

template <typename T, uint32_t componentCnt, class Enable = void>
struct TypeGL : TypeGLMiddleLayer<T> {
  TypeGL(const bool useInt64);
  TypeGL(const TypeGL<T, componentCnt>& typeGL) : TypeGLMiddleLayer<T>(typeGL) {}
  ~TypeGL() override = default;

  TypeGLShPtr clone() const override {
    return std::make_shared<TypeGL<T, componentCnt>>(*this);
  }

  uint32_t numComponents() const override { return componentCnt; }
  uint32_t numBytes() const override { return sizeof(T) * numComponents(); }
  uint32_t numComponentBytes() const override { return sizeof(T); }
};

template <typename T, uint32_t componentCnt>
struct TypeGL<
    T,
    componentCnt,
    typename std::enable_if<BaseTypeGL::is_convertible_to_float<T>::value>::type>
    : TypeGLMiddleLayer<T> {
  TypeGL(const bool useInt64,
         const bool useAsFloat = false,
         const bool normalize = false);
  TypeGL(const TypeGL<T, componentCnt>& typeGL) : TypeGLMiddleLayer<T>(typeGL) {}
  ~TypeGL() override = default;

  TypeGLShPtr clone() const override {
    return std::make_shared<TypeGL<T, componentCnt>>(*this);
  }

  uint32_t numComponents() const override { return componentCnt; }
  uint32_t numBytes() const override { return sizeof(T) * numComponents(); }
  uint32_t numComponentBytes() const override { return sizeof(T); }

  void setUseAsFloat(const bool useAsFloat, const bool normalize = false) {
    BaseTypeGL::_setUseAsFloat(useAsFloat, normalize);
  }
};

// SPECIALIZATIONS

// BOOL:

template <>
TypeGL<bool, 1>::TypeGL(const bool useInt64);

template <>
TypeGL<bool, 2>::TypeGL(const bool useInt64);

template <>
TypeGL<bool, 3>::TypeGL(const bool useInt64);

template <>
TypeGL<bool, 4>::TypeGL(const bool useInt64);

// UNSIGNED INT:

template <>
TypeGL<uint32_t, 1>::TypeGL(const bool useInt64,
                            const bool useAsFloat,
                            const bool normalize);

template <>
TypeGL<uint32_t, 2>::TypeGL(const bool useInt64,
                            const bool useAsFloat,
                            const bool normalize);

template <>
TypeGL<uint32_t, 3>::TypeGL(const bool useInt64,
                            const bool useAsFloat,
                            const bool normalize);

template <>
TypeGL<uint32_t, 4>::TypeGL(const bool useInt64,
                            const bool useAsFloat,
                            const bool normalize);

// INT:

template <>
TypeGL<int32_t, 1>::TypeGL(const bool useInt64,
                           const bool useAsFloat,
                           const bool normalize);

template <>
TypeGL<int32_t, 2>::TypeGL(const bool useInt64,
                           const bool useAsFloat,
                           const bool normalize);

template <>
TypeGL<int32_t, 3>::TypeGL(const bool useInt64,
                           const bool useAsFloat,
                           const bool normalize);

template <>
TypeGL<int32_t, 4>::TypeGL(const bool useInt64,
                           const bool useAsFloat,
                           const bool normalize);

// FLOAT

template <>
TypeGL<float, 1>::TypeGL(const bool useInt64);

template <>
TypeGL<float, 2>::TypeGL(const bool useInt64);

template <>
TypeGL<float, 3>::TypeGL(const bool useInt64);

template <>
TypeGL<float, 4>::TypeGL(const bool useInt64);

template <>
TypeGL<float, 6>::TypeGL(const bool useInt64);

// DOUBLE

template <>
TypeGL<double, 1>::TypeGL(const bool useInt64,
                          const bool useAsFloat,
                          const bool normalize);

template <>
TypeGL<double, 2>::TypeGL(const bool useInt64,
                          const bool useAsFloat,
                          const bool normalize);

template <>
TypeGL<double, 3>::TypeGL(const bool useInt64,
                          const bool useAsFloat,
                          const bool normalize);

template <>
TypeGL<double, 4>::TypeGL(const bool useInt64,
                          const bool useAsFloat,
                          const bool normalize);

template <>
TypeGL<double, 6>::TypeGL(const bool useInt64,
                          const bool useAsFloat,
                          const bool normalize);
// UINT64

template <>
TypeGL<uint64_t, 1>::TypeGL(const bool useInt64);

template <>
TypeGL<uint64_t, 2>::TypeGL(const bool useInt64);

template <>
TypeGL<uint64_t, 3>::TypeGL(const bool useInt64);

template <>
TypeGL<uint64_t, 4>::TypeGL(const bool useInt64);

// INT64

template <>
TypeGL<int64_t, 1>::TypeGL(const bool useInt64);

template <>
TypeGL<int64_t, 2>::TypeGL(const bool useInt64);

template <>
TypeGL<int64_t, 3>::TypeGL(const bool useInt64);

template <>
TypeGL<int64_t, 4>::TypeGL(const bool useInt64);

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_TYPEGL_H_
