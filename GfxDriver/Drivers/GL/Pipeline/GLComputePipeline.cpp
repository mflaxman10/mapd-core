#include "GfxDriver/Drivers/GL/Pipeline/GLComputePipeline.h"

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/Resources/Utils.h"

namespace gfx {
namespace GL {

GLComputePipeline::GLComputePipeline(const DeviceContext& device_ctx,
                                     std::string_view resource_tracking_string,
                                     const Material* material)
    : Pipeline(device_ctx, resource_tracking_string, nullptr, material, nullptr) {
  setUsable();
}

GLComputePipeline::~GLComputePipeline() {
  cleanupResource();
}

void GLComputePipeline::cleanupResourceBase() {
  makeEmpty();
}

void GLComputePipeline::makeEmpty() {}

void GLComputePipeline::bind() const {
  OpenGLContext& gl_context = getOpenGLContextNonConst(this);
  gl_context.bindMaterial(material_);
}

}  // namespace GL
}  // namespace gfx
