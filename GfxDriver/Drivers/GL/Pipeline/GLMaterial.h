#pragma once

#include "GfxDriver/Pipeline/Material.h"

#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"

namespace GfxDriver {
namespace GL {

class GLMaterial : public Material {
 public:
  explicit GLMaterial(const DeviceContext& device_ctx,
                      const std::string& resource_tracking_string,
                      ShaderManager::BuilderShPtrVector& builders)
      : Material(device_ctx, resource_tracking_string, builders) {}
  explicit GLMaterial(const DeviceContext& device_ctx, const Material& material_to_clone)
      : Material(device_ctx, material_to_clone) {}
  GLMaterial() = delete;
  ~GLMaterial() = default;

  void prepareForRendering() override;
  void unprepareForRendering() override;
};

}  // namespace GL
}  // namespace GfxDriver
