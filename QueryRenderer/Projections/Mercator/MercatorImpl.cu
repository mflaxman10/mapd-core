#include "../thrust/SpatialProjectionTransform.h"
#include "MercatorPolicy.h"

#include <GfxDriver/Math/Constants.h>

namespace QueryRenderer {

using ::GfxDriver::Math::DEGTORAD_d;

struct x_functor : thrust::ThrustProjectionFunctor {
  inline __host__ __device__ double conv_4326_900913(const double x) const {
    double inRadians = x * DEGTORAD_d;
    return (inRadians + M_PI) / (2.0 * M_PI);
  }

  __host__ __device__ double operator()(const double& x) const {
    return conv_4326_900913(x);
  }

  __host__ __device__ double operator()(
      const ::thrust::tuple<double, int64_t>& val) const {
    return conv_4326_900913(::thrust::get<0>(val));
  }
};

struct y_functor : thrust::ThrustProjectionFunctor {
  inline __host__ __device__ double conv_4326_900913(const double y) const {
    double inRadians = y * DEGTORAD_d;
    double inArg = M_PI_4 + inRadians * 0.5;
    return (M_PI + log(tan(inArg))) / (2.0 * M_PI);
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
                                     const int64_t* const invalidkey) const {
  thrust::ThrustProjectionTransform::transform(thrust_context,
                                               handle,
                                               num_bytes,
                                               x_attr_name,
                                               data_layout,
                                               invalidkey,
                                               x_functor());
}

void MercatorTransformationPolicy::y(DataMgrThrustContext& thrust_context,
                                     int8_t* handle,
                                     uint64_t num_bytes,
                                     const BufferLayoutShPtr& data_layout,
                                     const std::string& y_attr_name,
                                     const int64_t* const invalidkey) const {
  thrust::ThrustProjectionTransform::transform(thrust_context,
                                               handle,
                                               num_bytes,
                                               y_attr_name,
                                               data_layout,
                                               invalidkey,
                                               y_functor());
}

double MercatorTransformationPolicy::transformX(double x) {
  return x_functor()(x);
}

double MercatorTransformationPolicy::transformY(double y) {
  return y_functor()(y);
}

}  // namespace QueryRenderer
