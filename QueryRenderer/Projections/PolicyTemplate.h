#ifndef QUERYRENDERER_PROJECTIONS_POLICYTMPL_
#define QUERYRENDERER_PROJECTIONS_POLICYTMPL_

#include <GfxDriver/Drivers/GL/Resources/Types.h>

namespace QueryRenderer {

using ::GfxDriver::BufferLayoutShPtr;

class ProjectionTransformationPolicy {
 public:
  virtual void x(DataMgrThrustContext& thrust_context,
                 int8_t* handle,
                 uint64_t num_bytes,
                 const BufferLayoutShPtr& data_layout,
                 const std::string& x_attr_name,
                 const int64_t* const invalidkey) const = 0;
  virtual void y(DataMgrThrustContext& thrust_context,
                 int8_t* handle,
                 uint64_t num_bytes,
                 const BufferLayoutShPtr& data_layout,
                 const std::string& y_attr_name,
                 const int64_t* const invalidkey) const = 0;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_PROJECTIONS_POLICYTMPL_
