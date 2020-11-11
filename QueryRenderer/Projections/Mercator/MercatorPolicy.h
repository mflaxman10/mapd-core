#pragma once

#include "QueryRenderer/Projections/PolicyTemplate.h"

namespace QueryRenderer {

using ::gfx::BufferLayoutShPtr;

class MercatorTransformationPolicy : public ProjectionTransformationPolicy {
 public:
  void x(DataMgrThrustContext& thrust_context,
         const InteropBufferInfo& interop_buffer_info,
         const BufferLayoutShPtr& data_layout,
         const std::string& x_attr_name) const override;

  void y(DataMgrThrustContext& thrust_context,
         const InteropBufferInfo& interop_buffer_info,
         const BufferLayoutShPtr& data_layout,
         const std::string& y_attr_name) const override;

  static double transformX(double x);
  static double transformY(double y);
};

}  // namespace QueryRenderer
