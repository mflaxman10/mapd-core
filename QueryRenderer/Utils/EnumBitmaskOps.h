#ifndef QUERYRENDERER_ENUM_BITMASK_OPS_H_
#define QUERYRENDERER_ENUM_BITMASK_OPS_H_

#include <type_traits>

/**
 * Template operators to add typesafe bitwise operators to enum classes.
 * These are intended for use with mask types, so shift operators are
 * not provided as they can lead to invalid bits being set.
 *
 * Example Usage:
 * enum class MyEnum : uint8_t {
 *   kEmpty = 0x00,
 *   kSomething = 0x01,
 *   kAnother = 0x02
 * };
 *
 * ENABLE_BITMASK_OPS(MyEnum)
 * MyEnum e = MyEnum::kSomething & MyEnum::kAnother;
 * */

namespace QueryRenderer {

template <typename T>
struct EnableBitmaskOps {
  static const bool enable = false;
};

template <typename T>
typename std::enable_if_t<EnableBitmaskOps<T>::enable, T> operator&(T lhs, T rhs) {
  using type = typename std::underlying_type_t<T>;
  return static_cast<T>(static_cast<type>(lhs) & static_cast<type>(rhs));
}
template <typename T>
typename std::enable_if_t<EnableBitmaskOps<T>::enable, T> operator|(T lhs, T rhs) {
  using type = typename std::underlying_type_t<T>;
  return static_cast<T>(static_cast<type>(lhs) | static_cast<type>(rhs));
}
template <typename T>
typename std::enable_if_t<EnableBitmaskOps<T>::enable, T> operator~(T t) {
  return static_cast<T>(~static_cast<std::underlying_type_t<T>>(t));
}
template <typename T>
typename std::enable_if_t<EnableBitmaskOps<T>::enable, T> operator|=(T& lhs, T rhs) {
  lhs = lhs | rhs;
  return lhs;
}
template <typename T>
typename std::enable_if_t<EnableBitmaskOps<T>::enable, T> operator&=(T& lhs, T rhs) {
  lhs = lhs & rhs;
  return lhs;
}

#define ENABLE_BITMASK_OPS(x)        \
  template <>                        \
  struct EnableBitmaskOps<x> {       \
    static const bool enable = true; \
  };

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_ENUM_BITMASK_OPS_H_
