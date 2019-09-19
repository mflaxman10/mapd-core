#pragma once

#include "GfxDriver/Enums.h"
#include "GfxDriver/Resources/Resource.h"
#include "GfxDriver/ShaderCompiler/ShaderReflection.h"
#include "GfxDriver/Types.h"

namespace GfxDriver {

class Shader : public Resource {
 public:
  explicit Shader(const DeviceContext& device_ctx)
      : Resource(device_ctx, ResourceType::kShader), program_id_(0) {}
  Shader() = delete;
  ~Shader() override {}

  ResourceHandle getResourceHandle() const final { return program_id_; }

  virtual bool hasUniformAttribute(const std::string& attr_name) const = 0;

  virtual void setSamplerAttribute(const std::string& attr_name,
                                   const Texture2d* texture) = 0;
  virtual void setSamplerAttribute(const std::string& attr_name,
                                   const Texture2dArray* texture_array) = 0;
  virtual void setSamplerArrayAttribute(const std::string& attr_name,
                                        const std::vector<Texture2d*>& textures) = 0;
  virtual void setSamplerArrayAttribute(
      const std::string& attr_name,
      const std::vector<Texture2dArray*>& texture_arrays) = 0;
  virtual void setSamplerTextureImageUnit(const std::string& attr_name,
                                          const uint32_t start_tex_img_unit) = 0;
  virtual uint32_t setSamplerArrayTextureImageUnit(const std::string& attr_name,
                                                   const uint32_t start_tex_img_unit,
                                                   const int num_elems_to_set = -1) = 0;

  // TODO(croot): support mip-maps
  virtual void setImageLoadStoreAttribute(const std::string& attr_name,
                                          const Texture2d* texture,
                                          const int layer_idx = 0) = 0;
  virtual void setImageLoadStoreAttribute(const std::string& attr_name,
                                          const Texture2dArray* texture_array,
                                          const int layer_idx = 0) = 0;
  virtual void setImageLoadStoreAttribute(const std::string& attr_name,
                                          const std::vector<Texture2d*>& textures) = 0;
  virtual void setImageLoadStoreImageUnit(const std::string& attr_name,
                                          const uint32_t start_img_unit) = 0;

  virtual void bindShaderStorageBufferToBlock(const std::string& block_name,
                                              const Buffer* ssbo) = 0;

  virtual bool hasVertexAttribute(const std::string& attr_name) const = 0;
  virtual uint32_t getVertexAttributeLocation(const std::string& attr_name) const = 0;

 protected:
  ResourceHandle program_id_;

  virtual const ShaderReflection::BufferAttrInfo& getUniformBlockAttrInfo(
      const std::string& attr_name) const = 0;

  using LocalUniformBufferCreationInfo = std::vector<std::pair<uint32_t, uint64_t>>;
  virtual const LocalUniformBufferCreationInfo& getLocalUniformBufferCreationInfo()
      const = 0;

  friend class Material;
};

}  // namespace GfxDriver
