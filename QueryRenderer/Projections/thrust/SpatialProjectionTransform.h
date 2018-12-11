#ifndef QUERYRENDERER_THRUST_SPATIALPROJECTIONTX_H_
#define QUERYRENDERER_THRUST_SPATIALPROJECTIONTX_H_

#include <thrust/device_ptr.h>
#include <thrust/execution_policy.h>
#include <thrust/functional.h>
#include <thrust/transform.h>

#include <GfxDriver/Drivers/GL/Resources/Types.h>
#include "../../Utils/thrust/ThrustGLBufferAttrItr.h"

#include <string>

namespace QueryRenderer {
namespace thrust {

struct ThrustProjectionFunctor : public ::thrust::unary_function<double, double> {
  virtual __host__ __device__ double operator()(const double& y) const = 0;
  virtual __host__ __device__ double operator()(
      const ::thrust::tuple<double, int64_t>& val) const = 0;
};

class ThrustProjectionTransform {
 public:
  struct is_valid {
    const int64_t _invalidkey;

    is_valid(const int64_t invalidkey) : _invalidkey(invalidkey) {}

    __host__ __device__ bool operator()(
        const ::thrust::tuple<double, int64_t>& val) const {
      return ::thrust::get<1>(val) != _invalidkey;
    }
  };

  template <class T>
  static void transform(int8_t* cuda_ptr,
                        uint64_t num_bytes,
                        const std::string& attr_name,
                        const ::GfxDriver::GL::GLBufferLayoutShPtr& data_layout_ptr,
                        const int64_t* const invalidkey,
                        T op) {
    std::shared_ptr<ThrustVboColumn<double>> vertex_attr_col;
    ::thrust::device_ptr<int8_t> cuda_thrust_ptr(cuda_ptr);
    vertex_attr_col = getThrustVboColumn<double>(
        cuda_thrust_ptr, num_bytes, attr_name, data_layout_ptr);

    std::shared_ptr<thrust::ThrustVboColumn<int64_t>> key_col;
    // TODO(croot): remove the hardcoded "key" and put it in a const somewhere, and remove
    // all references of hardcoded "key" attrname
    if (invalidkey && data_layout_ptr->hasAttribute("key") &&
        data_layout_ptr->getAttributeType("key") ==
            ::GfxDriver::GL::GLBufferAttrType::INT64) {
      key_col =
          getThrustVboColumn<int64_t>(cuda_thrust_ptr, num_bytes, "key", data_layout_ptr);
    }

    if (key_col) {
      auto zip_begin = ::thrust::make_zip_iterator(
          ::thrust::make_tuple(vertex_attr_col->begin(), key_col->begin()));
      auto zip_end = ::thrust::make_zip_iterator(
          ::thrust::make_tuple(vertex_attr_col->end(), key_col->end()));
      ::thrust::transform_if(::thrust::device,
                             zip_begin,
                             zip_end,
                             vertex_attr_col->begin(),
                             T(),
                             is_valid(*invalidkey));
    } else {
      ::thrust::transform(::thrust::device,
                          vertex_attr_col->begin(),
                          vertex_attr_col->end(),
                          vertex_attr_col->begin(),
                          T());
    }
  }
};

}  // namespace thrust
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_THRUST_SPATIALPROJECTIONTX_H_
