#pragma once

#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

#include "GfxDriver/Drivers/GL/Resources/GLResource.h"
#include "GfxDriver/Drivers/GL/Resources/GLShaderAttrInfo.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/RenderError.h"
#include "GfxDriver/Resources/Shader.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "GfxDriver/ShaderCompiler/ShaderRedecorator.h"
#include "GfxDriver/ShaderCompiler/ShaderReflection.h"

namespace GfxDriver {
namespace GL {

class GLShader : public Shader {
 public:
  explicit GLShader(const DeviceContext& deviceCtx);
  ~GLShader() override;

  bool hasUniformAttribute(const std::string& attrName) const final;

  void setSamplerAttribute(const std::string& attrName, const Texture2d* texture) final;
  void setSamplerAttribute(const std::string& attrName,
                           const Texture2dArray* textureArray) final;
  void setSamplerArrayAttribute(const std::string& attrName,
                                const std::vector<Texture2d*>& textures) final;
  void setSamplerArrayAttribute(const std::string& attrName,
                                const std::vector<Texture2dArray*>& textureArrays) final;
  void setSamplerTextureImageUnit(const std::string& attrName,
                                  const uint32_t startTexImageUnit) final;
  uint32_t setSamplerArrayTextureImageUnit(const std::string& attrName,
                                           const uint32_t startTexImageUnit,
                                           const int numElemsToSet = -1) final;

  // TODO(croot): support mip-maps
  void setImageLoadStoreAttribute(const std::string& attrName,
                                  const Texture2d* texture,
                                  const int layerIdx = 0) final;
  void setImageLoadStoreAttribute(const std::string& attrName,
                                  const Texture2dArray* textureArray,
                                  const int layerIdx = 0) final;
  void setImageLoadStoreAttribute(const std::string& attrName,
                                  const std::vector<Texture2d*>& textures) final;
  void setImageLoadStoreImageUnit(const std::string& attrName,
                                  const uint32_t startImgUnit) final;

  bool hasShaderStorageBlock(const std::string& blockName) const final;
  bool hasShaderStorageBlockAttribute(const std::string& attrName) const final;
  GLShaderBlockLayoutShPtr getShaderStorageBlockLayout(
      const std::string& blockName) const final;
  void bindShaderStorageBufferToBlock(const std::string& blockName,
                                      const Buffer* ssbo) final;

  bool hasVertexAttribute(const std::string& attrName) const final;
  uint32_t getVertexAttributeLocation(const std::string& attrName) const final;

 private:
  using UniformAttrMap =
      std::unordered_map<std::string, std::unique_ptr<UniformAttrInfo>>;
  using ShaderStorageBlockAttrMap =
      std::unordered_map<std::string, std::unique_ptr<ShaderStorageBlockAttrInfo>>;
  using CompileResult = std::pair<gl::GLint, std::string>;

  // called from public template method only
  const ShaderReflection::BufferAttrInfo& _getUniformBlockAttrInfo(
      const std::string& attrName) const;

  gl::GLuint _vertShaderId;
  gl::GLuint _geomShaderId;
  gl::GLuint _fragShaderId;

  ShaderManager::BuilderShPtrVector _builderPtrs;

  UniformAttrMap _uniformAttrs;
  ShaderStorageBlockAttrMap _shaderStorageBlockAttrs;
  ShaderRedecorator shader_redecorator_;

  // Create / destroy GLShader
  CompileResult _compileShader(ShaderManager::Builder& builder);
  CompileResult _linkProgram(const gl::GLuint programId);
  void _initResource(const std::string& resourceTrackingString,
                     const ShaderManager::BuilderShPtrVector& builders);
  void _cloneTo(GLShader& dest) const;
  void _cleanupResource() final;
  void _makeEmpty() final;

  // Reflection
  void _setupUniformBlocksAndAttrs();
  void _setupShaderStorageBlocksAndAttrs();

  UniformAttrInfo* _validateAttr(const std::string& attrName);
  UniformSamplerAttr* _validateSamplerAttr(const std::string& attrName);
  UniformImageLoadStoreAttr* _validateImageLoadStoreAttr(const std::string& attrName);
  ShaderStorageBlockAttrInfo* _validateShaderStorageBlockAttr(
      const std::string& blockName,
      const Buffer* ssbo);

  LocalUniformBufferCreationInfo local_uniform_buffer_creation_info_;
  const LocalUniformBufferCreationInfo& getLocalUniformBufferCreationInfo() const {
    return local_uniform_buffer_creation_info_;
  }

  friend class ::GfxDriver::GL::GLResourceManager;
};

}  // namespace GL
}  // namespace GfxDriver
