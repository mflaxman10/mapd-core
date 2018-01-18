#include "NumericUtils.h"
#include <Shared/sqltypes.h>

namespace QueryRenderer {

/*
 * int specializations
 */
template <>
int getNullValue<int>() {
  return NULL_INT;
}

/*
 * float specializations
 */
template <>
float getNullValue<float>() {
  return NULL_FLOAT;
}

/*
 * double specializations
 */
template <>
double getNullValue<double>() {
  return NULL_DOUBLE;
}

/*
 * int64_t specializations
 */
template <>
int64_t getNullValue<int64_t>() {
  return NULL_BIGINT;
}

}  // namespace QueryRenderer
