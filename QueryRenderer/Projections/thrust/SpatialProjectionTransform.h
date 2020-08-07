#pragma once

#include <string>

#include <thrust/device_ptr.h>
#include <thrust/execution_policy.h>
#include <thrust/functional.h>
#include <thrust/transform.h>

#include "GfxDriver/Resources/Types.h"
#include "QueryRenderer/Utils/thrust/ThrustBufferColumn.h"
#include "QueryRenderer/Utils/thrust/ThrustExecutionContext.h"

namespace QueryRenderer {

struct ThrustProjectionFunctor : public ::thrust::unary_function<double, double> {
  virtual __host__ __device__ double operator()(const double& y) const = 0;
  virtual __host__ __device__ double operator()(
      const ::thrust::tuple<double, int64_t>& val) const = 0;
};

class ThrustProjectionTransform {
 public:
  struct is_valid {
    const int64_t invalid_key_;

    is_valid(const int64_t invalid_key) : invalid_key_{invalid_key} {}

    __host__ __device__ bool operator()(
        const ::thrust::tuple<double, int64_t>& val) const {
      return ::thrust::get<1>(val) != invalid_key_;
    }
  };

  template <class T>
  static void transform(DataMgrThrustContext& context,
                        int8_t* cuda_data,
                        uint64_t num_bytes,
                        const std::string& attr_name,
                        const gfx::BufferLayoutShPtr& data_layout,
                        const int64_t* const invalid_key,
                        T op) {
    std::shared_ptr<ThrustBufferColumn<double>> vertex_attr_col;
    ::thrust::device_ptr<int8_t> cuda_thrust_ptr(cuda_data);
    vertex_attr_col = createThrustBufferColumn<double>(
        cuda_thrust_ptr, num_bytes, attr_name, data_layout);

    std::shared_ptr<ThrustBufferColumn<int64_t>> key_col;
    // TODO(croot): remove the hardcoded "key" and put it in a const somewhere, and remove
    // all references of hardcoded "key" attrname
    if (invalid_key && data_layout->hasAttribute("key") &&
        data_layout->getAttributeType("key") == gfx::BufferAttrType::kInt64) {
      key_col = createThrustBufferColumn<int64_t>(
          cuda_thrust_ptr, num_bytes, "key", data_layout);
    }

    if (key_col) {
      auto zip_begin = ::thrust::make_zip_iterator(
          ::thrust::make_tuple(vertex_attr_col->begin(), key_col->begin()));
      auto zip_end = ::thrust::make_zip_iterator(
          ::thrust::make_tuple(vertex_attr_col->end(), key_col->end()));
      ::thrust::transform_if(context.device_policy,
                             zip_begin,
                             zip_end,
                             vertex_attr_col->begin(),
                             T(),
                             is_valid(*invalid_key));
    } else {
      ::thrust::transform(context.device_policy,
                          vertex_attr_col->begin(),
                          vertex_attr_col->end(),
                          vertex_attr_col->begin(),
                          T());
    }
  }
};

}  // namespace QueryRenderer
