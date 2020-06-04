#pragma once

#include "GfxDriver/Drivers/GL/Resources/GLResource.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/RenderError.h"
#include "GfxDriver/Resources/Pipeline.h"

namespace gfx {
namespace GL {

class GLPipeline : public Pipeline {
 public:
  explicit GLPipeline(const DeviceContext& device_ctx,
                      const PipelineDescriptor* pipeline_descriptor,
                      const Material* material,
                      const PrimitiveAssembly* primitive_assembly,
                      const IndirectDrawVertexBuffer* indirect_draw_vertex_buffer,
                      const IndirectDrawIndexBuffer* indirect_draw_index_buffer);
  ~GLPipeline() override;

  ResourceHandle getResourceHandle() const final { return 0u; }

  DynamicStateBits getDynamicStateBits() const final { return DynamicStateBits::kAll; }

  void bind() const final;
  void compare() const final;

  static void unbind(OpenGLContext& gl_context);

 private:
  void cleanupResourceBase() final;
  void makeEmpty() final;

  friend class ::gfx::GL::GLResourceManager;
};

}  // namespace GL
}  // namespace gfx
