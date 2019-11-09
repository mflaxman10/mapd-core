#include "GfxDriver/Drivers/GL/Pipeline/GLMaterial.h"

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Resources/Buffer.h"

namespace GfxDriver {
namespace GL {

void GLMaterial::prepareForRendering() {
  // bind local uniform buffers
  auto gl_context = OpenGLContext::getGLFromDevice(device_ctx_);
  for (auto const& binding_and_ubo : local_uniform_buffers_) {
    gl_context->bindUniformBuffer(binding_and_ubo.first, binding_and_ubo.second);
  }
}

void GLMaterial::unprepareForRendering() {
  // unbind local uniform buffers
  auto gl_context = OpenGLContext::getGLFromDevice(device_ctx_);
  for (auto const& binding_and_ubo : local_uniform_buffers_) {
    gl_context->bindUniformBuffer(binding_and_ubo.first, nullptr);
  }
}

}  // namespace GL
}  // namespace GfxDriver
