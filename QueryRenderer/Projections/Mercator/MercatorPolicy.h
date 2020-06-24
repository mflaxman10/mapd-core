#ifndef QUERYRENDERER_PROJECTIONS_MERCATORPOLICY_
#define QUERYRENDERER_PROJECTIONS_MERCATORPOLICY_

#include "../PolicyTemplate.h"

namespace QueryRenderer {

using ::GfxDriver::BufferLayoutShPtr;

class MercatorTransformationPolicy : public ProjectionTransformationPolicy {
 public:
  void x(DataMgrThrustContext& thrust_context,
         int8_t* handle,
         uint64_t num_bytes,
         const BufferLayoutShPtr& data_layout,
         const std::string& x_attr_name,
         const int64_t* const invalidkey) const override;

  void y(DataMgrThrustContext& thrust_context,
         int8_t* handle,
         uint64_t num_bytes,
         const BufferLayoutShPtr& data_layout,
         const std::string& y_attr_name,
         const int64_t* const invalidkey) const override;

  static double transformX(double x);
  static double transformY(double y);
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_PROJECTIONS_MERCATORPOLICY_
