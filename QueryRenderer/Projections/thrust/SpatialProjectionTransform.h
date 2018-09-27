#ifndef QUERYRENDERER_THRUST_SPATIALPROJECTIONTX_H_
#define QUERYRENDERER_THRUST_SPATIALPROJECTIONTX_H_

#include <thrust/device_ptr.h>
#include <thrust/execution_policy.h>
#include <thrust/functional.h>
#include <thrust/transform.h>

#include <Rendering/Renderer/GL/Resources/Types.h>
#include "../../Utils/thrust/ThrustGLBufferAttrItr.h"

#include <string>

namespace QueryRenderer {
namespace thrust {

struct ThrustProjectionFunctor : public ::thrust::unary_function<double, double> {
  virtual __host__ __device__ double operator()(const double& y) const = 0;
};

class ThrustProjectionTransform {
 public:
  template <class T>
  static void transform(void* cuda_ptr,
                        unsigned int num_bytes,
                        const std::string& attr_name,
                        const ::Rendering::GL::GLBufferLayoutShPtr& data_layout_ptr,
                        T op) {
    std::shared_ptr<ThrustVboColumn<double>> vertex_attr_col;
    ::thrust::device_ptr<int8_t> cuda_thrust_ptr(static_cast<int8_t*>(cuda_ptr));
    vertex_attr_col = getThrustVboColumn<double>(
        cuda_thrust_ptr, num_bytes, attr_name, data_layout_ptr);

    ::thrust::transform(::thrust::device,
                        vertex_attr_col->begin(),
                        vertex_attr_col->end(),
                        vertex_attr_col->begin(),
                        T());
  }
};

}  // namespace thrust
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_THRUST_SPATIALPROJECTIONTX_H_
