#pragma once

#include "GfxDriver/Enums.h"
#include "GfxDriver/Resources/Resource.h"
#include "GfxDriver/ShaderCompiler/ShaderReflection.h"
#include "GfxDriver/Types.h"

#include "GfxDriver/Drivers/GL/Resources/Types.h"  // for GLShaderBlockLayoutShPtr

namespace GfxDriver {

class Shader : public Resource {
 public:
  explicit Shader(const DeviceContext& deviceCtx)
      : Resource(deviceCtx, ResourceType::kShader), _programId(0) {}
  Shader() = delete;
  ~Shader() override {}

  ResourceHandle getResourceHandle() const final { return _programId; }

  virtual bool hasUniformAttribute(const std::string& attrName) const = 0;

  virtual void setSamplerAttribute(const std::string& attrName,
                                   const Texture2d* texture) = 0;
  virtual void setSamplerAttribute(const std::string& attrName,
                                   const Texture2dArray* textureArray) = 0;
  virtual void setSamplerArrayAttribute(const std::string& attrName,
                                        const std::vector<Texture2d*>& textures) = 0;
  virtual void setSamplerArrayAttribute(
      const std::string& attrName,
      const std::vector<Texture2dArray*>& textureArrays) = 0;
  virtual void setSamplerTextureImageUnit(const std::string& attrName,
                                          const uint32_t startTexImageUnit) = 0;
  virtual uint32_t setSamplerArrayTextureImageUnit(const std::string& attrName,
                                                   const uint32_t startTexImageUnit,
                                                   const int numElemsToSet = -1) = 0;

  // TODO(croot): support mip-maps
  virtual void setImageLoadStoreAttribute(const std::string& attrName,
                                          const Texture2d* texture,
                                          const int layerIdx = 0) = 0;
  virtual void setImageLoadStoreAttribute(const std::string& attrName,
                                          const Texture2dArray* textureArray,
                                          const int layerIdx = 0) = 0;
  virtual void setImageLoadStoreAttribute(const std::string& attrName,
                                          const std::vector<Texture2d*>& textures) = 0;
  virtual void setImageLoadStoreImageUnit(const std::string& attrName,
                                          const uint32_t startImgUnit) = 0;

  virtual bool hasShaderStorageBlock(const std::string& blockName) const = 0;
  virtual bool hasShaderStorageBlockAttribute(const std::string& attrName) const = 0;
  virtual GL::GLShaderBlockLayoutShPtr getShaderStorageBlockLayout(
      const std::string& blockName) const = 0;
  virtual void bindShaderStorageBufferToBlock(const std::string& blockName,
                                              const Buffer* ssbo) = 0;

  virtual bool hasVertexAttribute(const std::string& attrName) const = 0;
  virtual uint32_t getVertexAttributeLocation(const std::string& attrName) const = 0;

 protected:
  ResourceHandle _programId;

  virtual const ShaderReflection::BufferAttrInfo& _getUniformBlockAttrInfo(
      const std::string& attrName) const = 0;

  using LocalUniformBufferCreationInfo = std::vector<std::pair<uint32_t, uint64_t>>;
  virtual const LocalUniformBufferCreationInfo& getLocalUniformBufferCreationInfo()
      const = 0;

  friend class Material;
};

}  // namespace GfxDriver
