#pragma once

#include "GfxDriver/Resources/Types.h"
#include "QueryRenderer/Interop/InteropBufferInfo.h"
#include "QueryRenderer/Utils/thrust/ThrustExecutionContext.h"

namespace QueryRenderer {

using ::gfx::BufferLayoutShPtr;

class ProjectionTransformationPolicy {
 public:
  virtual void x(DataMgrThrustContext& thrust_context,
                 const InteropBufferInfo& interop_buffer_info,
                 const BufferLayoutShPtr& data_layout,
                 const std::string& x_attr_name) const = 0;
  virtual void y(DataMgrThrustContext& thrust_context,
                 const InteropBufferInfo& interop_buffer_info,
                 const BufferLayoutShPtr& data_layout,
                 const std::string& y_attr_name) const = 0;
};

}  // namespace QueryRenderer
