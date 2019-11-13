#pragma once

#include <string>

#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/Types.h"

namespace GfxDriver {
namespace GL {

struct BaseTypeGL {
  BaseTypeGL() = delete;
  virtual ~BaseTypeGL() {}

  virtual TypeGLShPtr clone() const = 0;
  virtual uint32_t numComponents() const = 0;
  virtual uint32_t numBytes() const = 0;
  virtual uint32_t numComponentBytes() const = 0;

  BufferAttrType attrType() const { return attr_type_; }
  BufferAttrType baseType() const;
  std::string glEnumString() const { return to_string_enum(attr_type_); }
  std::string glslTypeString() const { return to_string_glsl(attr_type_); }

  inline friend bool operator==(const BaseTypeGL& lhs, const BaseTypeGL& rhs) {
    return (lhs.attr_type_ == rhs.attr_type_);
  }

  inline friend bool operator!=(const BaseTypeGL& lhs, const BaseTypeGL& rhs) {
    return (lhs.attr_type_ != rhs.attr_type_);
  }

 protected:
  BufferAttrType attr_type_;

  BaseTypeGL(const BufferAttrType attr_type) : attr_type_(attr_type) {}
};

template <typename T, uint32_t num_components>
struct TypeGL : BaseTypeGL {
  TypeGL(const BufferAttrType attr_type) : BaseTypeGL(attr_type) {}
  TypeGL() = delete;
  ~TypeGL() override = default;

  TypeGLShPtr clone() const override {
    return std::make_shared<TypeGL<T, num_components>>(*this);
  }

  uint32_t numComponents() const override { return num_components; }
  uint32_t numBytes() const override { return sizeof(T) * num_components; }
  uint32_t numComponentBytes() const override { return sizeof(T); }
};

// SPECIALIZATIONS

// UNSIGNED INT:

template <>
TypeGL<uint32_t, 1>::TypeGL();

template <>
TypeGL<uint32_t, 2>::TypeGL();

template <>
TypeGL<uint32_t, 3>::TypeGL();

template <>
TypeGL<uint32_t, 4>::TypeGL();

// INT:

template <>
TypeGL<int32_t, 1>::TypeGL();

template <>
TypeGL<int32_t, 2>::TypeGL();

template <>
TypeGL<int32_t, 3>::TypeGL();

template <>
TypeGL<int32_t, 4>::TypeGL();

// FLOAT

template <>
TypeGL<float, 1>::TypeGL();

template <>
TypeGL<float, 2>::TypeGL();

template <>
TypeGL<float, 3>::TypeGL();

template <>
TypeGL<float, 4>::TypeGL();

template <>
TypeGL<float, 6>::TypeGL();

// DOUBLE

template <>
TypeGL<double, 1>::TypeGL();

template <>
TypeGL<double, 2>::TypeGL();

template <>
TypeGL<double, 3>::TypeGL();

template <>
TypeGL<double, 4>::TypeGL();

template <>
TypeGL<double, 6>::TypeGL();
// UINT64

template <>
TypeGL<uint64_t, 1>::TypeGL();

template <>
TypeGL<uint64_t, 2>::TypeGL();

template <>
TypeGL<uint64_t, 3>::TypeGL();

template <>
TypeGL<uint64_t, 4>::TypeGL();

// INT64

template <>
TypeGL<int64_t, 1>::TypeGL();

template <>
TypeGL<int64_t, 2>::TypeGL();

template <>
TypeGL<int64_t, 3>::TypeGL();

template <>
TypeGL<int64_t, 4>::TypeGL();

}  // namespace GL
}  // namespace GfxDriver
