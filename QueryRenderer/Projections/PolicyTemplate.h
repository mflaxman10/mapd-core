#ifndef QUERYRENDERER_PROJECTIONS_POLICYTMPL_
#define QUERYRENDERER_PROJECTIONS_POLICYTMPL_

#include <Rendering/Renderer/GL/Resources/Types.h>

namespace QueryRenderer {

using ::Rendering::GL::Resources::GLBufferLayoutShPtr;

class ProjectionTransformationPolicy {
 public:
  virtual void x(void* handle,
                 unsigned int num_bytes,
                 const GLBufferLayoutShPtr& data_layout) const = 0;
  virtual void y(void* handle,
                 unsigned int num_bytes,
                 const GLBufferLayoutShPtr& data_layout) const = 0;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_PROJECTIONS_POLICYTMPL_
