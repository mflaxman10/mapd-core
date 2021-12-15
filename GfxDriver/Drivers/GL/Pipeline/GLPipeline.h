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
                      std::string_view resource_tracking_string,
                      const PipelineDescriptor* pipeline_descriptor,
                      const Material* material,
                      const PrimitiveAssembly* primitive_assembly);
  ~GLPipeline() override;

  ResourceHandle getResourceHandle() const final { return 0u; }
  ResourceHandle getPipelineHandle(uint32_t) const final { return 0u; }
  ResourceHandle getLayout() const final { return 0u; }

  Type getType() const final { return Type::kGraphics; }
  DynamicStateBits getDynamicStateBits() const final { return DynamicStateBits::kAll; }

  void bind() const;
  void compare() const;
  static void unbind(OpenGLContext& gl_context);

 private:
  void cleanupResourceBase() final;
  void makeEmpty() final;

  friend class ::gfx::GL::GLResourceManager;
};

}  // namespace GL
}  // namespace gfx
