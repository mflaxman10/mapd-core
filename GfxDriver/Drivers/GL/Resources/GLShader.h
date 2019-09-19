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
  explicit GLShader(const DeviceContext& device_ctx);
  ~GLShader() override;

  bool hasUniformAttribute(const std::string& attr_name) const final;

  void setSamplerAttribute(const std::string& attr_name, const Texture2d* texture) final;
  void setSamplerAttribute(const std::string& attr_name,
                           const Texture2dArray* texture_array) final;
  void setSamplerArrayAttribute(const std::string& attr_name,
                                const std::vector<Texture2d*>& textures) final;
  void setSamplerArrayAttribute(const std::string& attr_name,
                                const std::vector<Texture2dArray*>& texture_arrays) final;
  void setSamplerTextureImageUnit(const std::string& attr_name,
                                  const uint32_t start_tex_img_unit) final;
  uint32_t setSamplerArrayTextureImageUnit(const std::string& attr_name,
                                           const uint32_t start_tex_img_unit,
                                           const int num_elems_to_set = -1) final;

  // TODO(croot): support mip-maps
  void setImageLoadStoreAttribute(const std::string& attr_name,
                                  const Texture2d* texture,
                                  const int layer_idx = 0) final;
  void setImageLoadStoreAttribute(const std::string& attr_name,
                                  const Texture2dArray* texture_array,
                                  const int layer_idx = 0) final;
  void setImageLoadStoreAttribute(const std::string& attr_name,
                                  const std::vector<Texture2d*>& textures) final;
  void setImageLoadStoreImageUnit(const std::string& attr_name,
                                  const uint32_t start_img_unit) final;

  void bindShaderStorageBufferToBlock(const std::string& block_name,
                                      const Buffer* ssbo) final;

  bool hasVertexAttribute(const std::string& attr_name) const final;
  uint32_t getVertexAttributeLocation(const std::string& attr_name) const final;

 private:
  using UniformAttrMap =
      std::unordered_map<std::string, std::unique_ptr<UniformAttrInfo>>;
  using CompileResult = std::pair<gl::GLint, std::string>;

  // called from public template method only
  const ShaderReflection::BufferAttrInfo& getUniformBlockAttrInfo(
      const std::string& attr_name) const;

  gl::GLuint vert_shader_id_;
  gl::GLuint geom_shader_id_;
  gl::GLuint frag_shader_id_;

  ShaderManager::BuilderShPtrVector builders_;

  UniformAttrMap uniform_attrs_;
  ShaderRedecorator shader_redecorator_;

  // Create / destroy GLShader
  CompileResult compileShader(ShaderManager::Builder& builder);
  CompileResult linkProgram(const gl::GLuint program_id);
  void initResource(const std::string& resource_tracking_string,
                    const ShaderManager::BuilderShPtrVector& builders);
  void cloneTo(GLShader& dest) const;
  void cleanupResourceBase() final;
  void makeEmpty() final;

  // Reflection
  void setupUniformBlocksAndAttrs();

  UniformAttrInfo* validateAttr(const std::string& attr_name);
  UniformSamplerAttr* validateSamplerAttr(const std::string& attr_name);
  UniformImageLoadStoreAttr* validateImageLoadStoreAttr(const std::string& attr_name);

  LocalUniformBufferCreationInfo local_uniform_buffer_creation_info_;
  const LocalUniformBufferCreationInfo& getLocalUniformBufferCreationInfo() const {
    return local_uniform_buffer_creation_info_;
  }

  friend class ::GfxDriver::GL::GLResourceManager;
};

}  // namespace GL
}  // namespace GfxDriver
