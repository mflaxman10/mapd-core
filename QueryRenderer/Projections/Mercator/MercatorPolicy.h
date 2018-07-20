#ifndef QUERYRENDERER_PROJECTIONS_MERCATORPOLICY_
#define QUERYRENDERER_PROJECTIONS_MERCATORPOLICY_

#include "../PolicyTemplate.h"

namespace QueryRenderer {

using ::Rendering::GL::Resources::GLBufferLayoutShPtr;

class MercatorTransformationPolicy : public ProjectionTransformationPolicy {
 public:
  void x(void* handle,
         unsigned int num_bytes,
         const GLBufferLayoutShPtr& data_layout) const override;

  void y(void* handle,
         unsigned int num_bytes,
         const GLBufferLayoutShPtr& data_layout) const override;

  static double transformX(double x);
  static double transformY(double y);
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_PROJECTIONS_MERCATORPOLICY_
