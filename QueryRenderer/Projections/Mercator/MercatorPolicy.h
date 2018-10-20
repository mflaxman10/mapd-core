#ifndef QUERYRENDERER_PROJECTIONS_MERCATORPOLICY_
#define QUERYRENDERER_PROJECTIONS_MERCATORPOLICY_

#include "../PolicyTemplate.h"

namespace QueryRenderer {

using ::GfxDriver::GL::GLBufferLayoutShPtr;

class MercatorTransformationPolicy : public ProjectionTransformationPolicy {
 public:
  void x(void* handle,
         uint64_t num_bytes,
         const GLBufferLayoutShPtr& data_layout) const override;

  void y(void* handle,
         uint64_t num_bytes,
         const GLBufferLayoutShPtr& data_layout) const override;

  static double transformX(double x);
  static double transformY(double y);
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_PROJECTIONS_MERCATORPOLICY_
