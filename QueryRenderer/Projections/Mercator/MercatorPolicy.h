#pragma once

#include "QueryRenderer/Projections/PolicyTemplate.h"

namespace QueryRenderer {

using ::gfx::BufferLayoutShPtr;

class MercatorTransformationPolicy : public ProjectionTransformationPolicy {
 public:
  void x(DataMgrThrustContext& thrust_context,
         int8_t* handle,
         uint64_t num_bytes,
         const BufferLayoutShPtr& data_layout,
         const std::string& x_attr_name,
         const int64_t* const invalid_key) const override;

  void y(DataMgrThrustContext& thrust_context,
         int8_t* handle,
         uint64_t num_bytes,
         const BufferLayoutShPtr& data_layout,
         const std::string& y_attr_name,
         const int64_t* const invalid_key) const override;

  static double transformX(double x);
  static double transformY(double y);
};

}  // namespace QueryRenderer
