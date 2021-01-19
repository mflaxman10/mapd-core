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
                      ShaderCacheShPtrVector& shader_caches);
  explicit GLMaterial(const DeviceContext& device_ctx, const Material& material_to_clone);
  GLMaterial() = delete;
  ~GLMaterial();

  //
  // Material
  //
  void clearResourceBindingCache() final;

  void setSamplerAttribute(std::string_view attr_name, const Texture2d& texture) final;
  void setSamplerAttribute(std::string_view attr_name,
                           const Texture2dArray& texture_array) final;
  void setSamplerArrayAttribute(
      std::string_view attr_name,
      const std::vector<resource_ptr<Texture2dArray>>& texture_arrays) final;
  void setImageLoadStoreAttribute(std::string_view attr_name,
                                  const Texture2d& texture) final;
  void setImageLoadStoreAttribute(std::string_view attr_name,
                                  const Texture2dArray& texture_array) final;
  void setImageLoadStoreAttribute(std::string_view attr_name,
                                  const Texture2dArray*& texture_array) final;
  void setImageLoadStoreAttribute(std::string_view attr_name,
                                  const std::vector<Texture2d*>& textures) final;
  void bindShaderStorageBufferToBlock(std::string_view block_name,
                                      const ShaderStorageBuffer* ssbo) final;

  //
  // GLMaterial
  //
  void bindResources() const;
  void unbindResources() const;

  const GLShaderProgram* getMaterialShaderProgram() const {
    return shader_program_.get();
  }

 private:
  struct BindingCache;

  resource_ptr<GLShaderProgram> shader_program_;
  std::unique_ptr<BindingCache> binding_cache_;

  void createShaderProgram();
  void destroyShaderProgram();
};

}  // namespace GL
}  // namespace gfx
