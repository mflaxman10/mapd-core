#include "QueryRenderer/Projections/Mercator/MercatorPolicy.h"

#include "GfxDriver/Math/Constants.h"
#include "QueryRenderer/Projections/thrust/SpatialProjectionTransform.h"

namespace QueryRenderer {

using ::gfx::Math::DEGTORAD_d;

struct x_functor : ThrustProjectionFunctor {
  inline __host__ __device__ double conv_4326_900913(const double x) const {
    double in_radians = x * DEGTORAD_d;
    return (in_radians + M_PI) / (2.0 * M_PI);
  }

  __host__ __device__ double operator()(const double& x) const {
    return conv_4326_900913(x);
  }

  __host__ __device__ double operator()(
      const ::thrust::tuple<double, int64_t>& val) const {
    return conv_4326_900913(::thrust::get<0>(val));
  }
};

struct y_functor : ThrustProjectionFunctor {
  inline __host__ __device__ double conv_4326_900913(const double y) const {
    double in_radians = y * DEGTORAD_d;
    double in_arg = M_PI_4 + in_radians * 0.5;
    return (M_PI + log(tan(in_arg))) / (2.0 * M_PI);
  }

  __host__ __device__ double operator()(const double& y) const {
    return conv_4326_900913(y);
  }

  __host__ __device__ double operator()(
      const ::thrust::tuple<double, int64_t>& val) const {
    return conv_4326_900913(::thrust::get<0>(val));
  }
};

void MercatorTransformationPolicy::x(DataMgrThrustContext& thrust_context,
                                     int8_t* handle,
                                     uint64_t num_bytes,
                                     const BufferLayoutShPtr& data_layout,
                                     const std::string& x_attr_name,
                                     const int64_t* const invalid_key) const {
  ThrustProjectionTransform::transform(thrust_context,
                                       handle,
                                       num_bytes,
                                       x_attr_name,
                                       data_layout,
                                       invalid_key,
                                       x_functor());
}

void MercatorTransformationPolicy::y(DataMgrThrustContext& thrust_context,
                                     int8_t* handle,
                                     uint64_t num_bytes,
                                     const BufferLayoutShPtr& data_layout,
                                     const std::string& y_attr_name,
                                     const int64_t* const invalid_key) const {
  ThrustProjectionTransform::transform(thrust_context,
                                       handle,
                                       num_bytes,
                                       y_attr_name,
                                       data_layout,
                                       invalid_key,
                                       y_functor());
}

double MercatorTransformationPolicy::transformX(double x) {
  return x_functor()(x);
}

double MercatorTransformationPolicy::transformY(double y) {
  return y_functor()(y);
}

}  // namespace QueryRenderer
