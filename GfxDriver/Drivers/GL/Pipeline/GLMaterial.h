#pragma once

#include "GfxDriver/Pipeline/Material.h"

#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"

namespace gfx {
namespace GL {

class GLMaterial : public Material {
 public:
  explicit GLMaterial(const DeviceContext& device_ctx,
                      std::string_view resource_tracking_string,
                      ShaderCacheShPtrVector& caches)
      : Material(device_ctx, resource_tracking_string, caches) {}
  explicit GLMaterial(const DeviceContext& device_ctx, const Material& material_to_clone)
      : Material(device_ctx, material_to_clone) {}
  GLMaterial() = delete;
  ~GLMaterial() = default;

  void prepareForRendering() const override;
  void unprepareForRendering() const override;
};

}  // namespace GL
}  // namespace gfx
