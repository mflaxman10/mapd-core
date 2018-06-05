#ifndef QUERYRENDERER_NUMERICUTILS_H_
#define QUERYRENDERER_NUMERICUTILS_H_

#include <string>
#include <typeinfo>
#include <Rendering/RenderError.h>

namespace QueryRenderer {

template <typename T>
T getNullValue() {
  THROW_RUNTIME_EX("Values for nulls of type " + std::string(typeid(T).name()) + " is not currently supported.");
  return T();
}

template <typename T>
bool isNullValue(const T val) {
  return val == getNullValue<T>();
}

template <typename T, typename std::enable_if<std::is_arithmetic<T>::value>::type* = nullptr>
struct FloatingPtTypeSelector {
  using type = float;
};

/*
 * int specializations
 */
template <>
int getNullValue<int>();

/*
 * uint specializations
 */
template <>
unsigned int getNullValue<unsigned int>();

/*
 * float specializations
 */
template <>
float getNullValue<float>();

/*
 * double specializations
 */
template <>
double getNullValue<double>();

template <>
struct FloatingPtTypeSelector<double> {
  using type = double;
};

/*
 * int64 specializations
 */
template <>
int64_t getNullValue<int64_t>();

template <>
struct FloatingPtTypeSelector<int64_t> {
  using type = double;
};

/*
 * uint64 specializations
 */
template <>
uint64_t getNullValue<uint64_t>();

template <>
struct FloatingPtTypeSelector<uint64_t> {
  using type = double;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_NUMERICUTILS_H_
