#pragma once

#include "GfxDriver/Resources/Types.h"
#include "QueryRenderer/Utils/thrust/ThrustExecutionContext.h"

namespace QueryRenderer {

using ::gfx::BufferLayoutShPtr;

class ProjectionTransformationPolicy {
 public:
  virtual void x(DataMgrThrustContext& thrust_context,
                 int8_t* handle,
                 uint64_t num_bytes,
                 const BufferLayoutShPtr& data_layout,
                 const std::string& x_attr_name,
                 const int64_t* const invalid_key) const = 0;
  virtual void y(DataMgrThrustContext& thrust_context,
                 int8_t* handle,
                 uint64_t num_bytes,
                 const BufferLayoutShPtr& data_layout,
                 const std::string& y_attr_name,
                 const int64_t* const invalidkey) const = 0;
};

}  // namespace QueryRenderer
