#pragma once

#include "GfxDriver/Drivers/GL/Resources/Types.h"  // for GLShaderBlockLayoutShPtr
#include "GfxDriver/Resources/Shader.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "GfxDriver/ShaderCompiler/ShaderReflection.h"

#include <vector>

namespace GfxDriver {

class Material {
 public:
  explicit Material(const DeviceContext& device_ctx,
                    const std::string& resource_tracking_string,
                    ShaderManager::BuilderShPtrVector& builders);
  explicit Material(const DeviceContext& device_ctx, const Material& material_to_clone);
  Material() = delete;
  virtual ~Material();

  const DeviceContext& getDeviceContext() const { return device_ctx_; }

  void shutdown();

  // accessor for the owned Shader
  // should only be used by DeviceContext::bindMaterial()
  Shader* getMaterialShader() const { return shader_; }

  bool hasUniformAttribute(const std::string& attr_name) const;

  // TODO(croot): this doesn't work if called like so:
  // shader.setUniformAttribute("attrName", 1+2);
  // Need to find a way to deal with this
  template <typename T>
  void setUniformAttribute(const std::string& attr_name, const T attr_value) {
    auto const& ai = shader_->_getUniformBlockAttrInfo(attr_name);
    setUniformBlockAttribute(ai, (void*)&attr_value, sizeof(T));
  }

  template <typename T>
  void setUniformAttribute(const std::string& attr_name,
                           const std::vector<T>& attr_value,
                           const bool check_full_size = true) {
    auto const& ai = shader_->_getUniformBlockAttrInfo(attr_name);
    // arrays must be expanded to minimum stride of 16
    for (uint32_t i = 0; i < attr_value.size(); i++) {
      setUniformBlockAttribute(ai, (void*)&attr_value[i], sizeof(T), i);
    }
  }

  template <typename T, size_t N>
  void setUniformAttribute(const std::string& attr_name,
                           const std::array<T, N>& attr_value) {
    auto const& ai = shader_->_getUniformBlockAttrInfo(attr_name);
    setUniformBlockAttribute(ai, (void*)&attr_value[0], sizeof(T) * N);
  }
  // note specialization for <float, 6> below

  // these are just facaded to the Shader for now
  // @TODO(se) anything which references new reflection can come up into Material
  // for now that would require exposing Shader::_builderPtrs (is that OK?)
  void setSamplerAttribute(const std::string& attr_name, const Texture2d* texture);
  void setSamplerAttribute(const std::string& attr_name,
                           const Texture2dArray* texture_array);
  void setSamplerArrayAttribute(const std::string& attr_name,
                                const std::vector<Texture2d*>& textures);
  void setSamplerArrayAttribute(const std::string& attr_name,
                                const std::vector<Texture2dArray*>& texture_arrays);
  void setSamplerTextureImageUnit(const std::string& attr_name,
                                  const uint32_t start_tex_image_unit);
  uint32_t setSamplerArrayTextureImageUnit(const std::string& attr_name,
                                           const uint32_t start_tex_image_unit,
                                           const int num_elems_to_set = -1);
  void setImageLoadStoreAttribute(const std::string& attr_name,
                                  const Texture2d* texture,
                                  const int layer_idx = 0);
  void setImageLoadStoreAttribute(const std::string& attr_name,
                                  const Texture2dArray* texture_array,
                                  const int layer_idx = 0);
  void setImageLoadStoreAttribute(const std::string& attr_name,
                                  const std::vector<Texture2d*>& textures);
  void setImageLoadStoreImageUnit(const std::string& attr_name,
                                  const uint32_t start_img_unit);
  bool hasShaderStorageBlock(const std::string& block_name) const;
  bool hasShaderStorageBlockAttribute(const std::string& attr_name) const;
  GL::GLShaderBlockLayoutShPtr getShaderStorageBlockLayout(
      const std::string& block_name) const;
  void bindShaderStorageBufferToBlock(const std::string& block_name, const Buffer* ssbo);
  bool hasVertexAttribute(const std::string& attr_name) const;
  uint32_t getVertexAttributeLocation(const std::string& attr_name) const;

  // this takes the place of bindLocalUniformBuffers() and will get folded up into
  // pipeline
  virtual void prepareForRendering() = 0;

 protected:
  const DeviceContext& device_ctx_;
  Shader* shader_;
  std::unordered_map<int, Buffer*> local_uniform_buffers_;

  void setUniformBlockAttribute(const ShaderReflection::BufferAttrInfo& ai,
                                void* attrValueBytes,
                                uint32_t attrSize,
                                uint32_t vectorIndex = 0);

  void createLocalUniformBuffersForShader(const std::string& resource_tracking_string);
};

// specialization declaration of setUniformAttribute<float, 6>
template <>
void Material::setUniformAttribute<float, 6>(const std::string& attr_name,
                                             const std::array<float, 6>& attr_value);

};  // namespace GfxDriver
