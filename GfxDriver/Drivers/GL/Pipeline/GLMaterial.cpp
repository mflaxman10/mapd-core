#include "GfxDriver/Drivers/GL/Pipeline/GLMaterial.h"

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Resources/Buffer.h"
#include "GfxDriver/Resources/UniformBuffer.h"

namespace gfx {
namespace GL {

void GLMaterial::prepareForRendering() const {
  // bind local uniform buffers
  auto gl_context = OpenGLContext::getGLFromDevice(device_ctx_);
  for (auto const& binding_and_ubo : local_uniform_buffers_) {
    gl_context->bindUniformBuffer(
        binding_and_ubo.first,
        dynamic_cast<UniformBuffer*>(binding_and_ubo.second.get()));
  }
}

void GLMaterial::unprepareForRendering() const {
  // unbind local uniform buffers
  auto gl_context = OpenGLContext::getGLFromDevice(device_ctx_);
  for (auto const& binding_and_ubo : local_uniform_buffers_) {
    gl_context->bindUniformBuffer(binding_and_ubo.first, nullptr);
  }
}

}  // namespace GL
}  // namespace gfx
