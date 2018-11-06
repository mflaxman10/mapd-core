#include "NumericUtils.h"

namespace QueryRenderer {

template <>
float getNullValueFromTypeInfo<float>(const SQLTypeInfo& type_info) {
  switch (type_info.get_type()) {
    case kNUMERIC:
    case kDECIMAL:
      return static_cast<float>(NULL_BIGINT);
    case kFLOAT:
      return NULL_FLOAT;
    default:
#ifndef __CUDACC__
      THROW_RUNTIME_EX("Converting float null values to SQL type " +
                       type_info.get_type_name() + " is not currently supported.");
#else
      CHECK(false) << type_info.get_type();
#endif  // not __CUDACC__
  }
  return 0;
}

template <>
double getNullValueFromTypeInfo<double>(const SQLTypeInfo& type_info) {
  switch (type_info.get_type()) {
    case kNUMERIC:
    case kDECIMAL:
      return static_cast<double>(NULL_BIGINT);
    case kFLOAT:
      return static_cast<double>(NULL_FLOAT);
    case kDOUBLE:
      return NULL_DOUBLE;
    default:
#ifndef __CUDACC__
      THROW_RUNTIME_EX("Converting double null values to SQL type " +
                       type_info.get_type_name() + " is not currently supported.");
#else
      CHECK(false) << type_info.get_type();
#endif  // not __CUDACC__
  }
  return 0;
}

}  // namespace QueryRenderer
