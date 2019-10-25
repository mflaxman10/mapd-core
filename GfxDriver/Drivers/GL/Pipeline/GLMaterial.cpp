#include "GfxDriver/Drivers/GL/Pipeline/GLMaterial.h"

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Resources/Buffer.h"

namespace GfxDriver {
namespace GL {

void GLMaterial::prepareForRendering() {
  // bind local uniform buffers
  auto gl_context = OpenGLContext::getGLFromDevice(device_ctx_);
  for (auto const& [buffer_binding, ubo] : local_uniform_buffers_) {
    gl_context->bindUniformBuffer(buffer_binding, ubo);
  }
}

void GLMaterial::unprepareForRendering() {
  // unbind local uniform buffers
  auto gl_context = OpenGLContext::getGLFromDevice(device_ctx_);
  for (auto const& [buffer_binding, ubo] : local_uniform_buffers_) {
    gl_context->bindUniformBuffer(buffer_binding, nullptr);
  }
}

}  // namespace GL
}  // namespace GfxDriver
