#pragma once

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"

namespace gfx {
namespace GL {

class GLPipelineDescriptor : public PipelineDescriptor {
 public:
  GLPipelineDescriptor() = default;
  ~GLPipelineDescriptor() final;

  void activate(OpenGLContext& gl_context) const;
  void compare(OpenGLContext& gl_context) const;
};

}  // namespace GL
}  // namespace gfx
