#include "GfxDriver/Drivers/GL/Pipeline/GLMaterial.h"

#include "GfxDriver/Resources/Buffer.h"

namespace GfxDriver {

void GLMaterial::prepareForRendering() {
  // bind local uniform buffers
  for (auto const& [buffer_binding, ubo_ptr] : local_uniform_buffers_) {
    MAPD_CHECK_GL_ERROR(glBindBufferBase(
        gl::GL_UNIFORM_BUFFER, buffer_binding, ubo_ptr->getResourceHandle()));
  }
}

}  // namespace GfxDriver
