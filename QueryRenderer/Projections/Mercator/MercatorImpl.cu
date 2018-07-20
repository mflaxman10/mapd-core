#include "../thrust/SpatialProjectionTransform.h"
#include "MercatorPolicy.h"

#include <Rendering/Math/Constants.h>

namespace QueryRenderer {

using ::Rendering::GL::Resources::GLLayoutManagerBuffer;
using ::Rendering::Math::DEGTORAD_d;

struct x_functor : thrust::ThrustProjectionFunctor {
  __host__ __device__ double operator()(const double& x) const {
    double inRadians = x * DEGTORAD_d;
    return (inRadians + M_PI) / (2.0 * M_PI);
  }
};

struct y_functor : thrust::ThrustProjectionFunctor {
  __host__ __device__ double operator()(const double& y) const {
    double inRadians = y * DEGTORAD_d;
    double inArg = M_PI_4 + inRadians * 0.5;
    return (M_PI + log(tan(inArg))) / (2.0 * M_PI);
  }
};

void MercatorTransformationPolicy::x(void* handle,
                                     unsigned int num_bytes,
                                     const GLBufferLayoutShPtr& data_layout) const {
  thrust::ThrustProjectionTransform::transform(
      handle, num_bytes, "x", data_layout, x_functor());
}

void MercatorTransformationPolicy::y(void* handle,
                                     unsigned int num_bytes,
                                     const GLBufferLayoutShPtr& data_layout) const {
  thrust::ThrustProjectionTransform::transform(
      handle, num_bytes, "y", data_layout, y_functor());
}

double MercatorTransformationPolicy::transformX(double x) {
  return x_functor()(x);
}

double MercatorTransformationPolicy::transformY(double y) {
  return y_functor()(y);
}

}  // namespace QueryRenderer
