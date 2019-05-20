#ifndef GFXDRIVER_GL_RESOURCES_GLSHADER_H_
#define GFXDRIVER_GL_RESOURCES_GLSHADER_H_

#include "../../../RenderError.h"
#include "../Types.h"

#include "GLResource.h"
#include "GLShaderAttrInfo.h"
#include "Types.h"

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include <GfxDriver/ShaderCompiler/ShaderManager.h>

namespace GfxDriver {
namespace GL {

class GLShader : public Resource {
 public:
  using UniformSubroutineAttrMap =
      std::unordered_map<std::string, std::unique_ptr<UniformSubroutineAttrInfo>>;
  using CompileResult = std::pair<gl::GLint, std::string>;

  ~GLShader() override;

  ResourceHandle getResourceHandle() const final { return _programId; }

  bool hasUniformAttribute(const std::string& attrName);
  gl::GLenum getUniformAttributeGLType(const std::string& attrName);

  bool hasSubroutine(const std::string& attrName);

  const UniformSubroutineAttrMap& getUniformSubroutineAttrMap() const {
    return _uniformSubroutineAttrs;
  }

  // TODO(croot): this doesn't work if called like so:
  // shader.setUniformAttribute("attrName", 1+2);
  // Need to find a way to deal with this
  template <typename T>
  void setUniformAttribute(const std::string& attrName, const T attrValue) {
    for (const auto& uba : _uniformBlockAttrs) {
      if (uba.second->activeAttrs.find(attrName) != uba.second->activeAttrs.end()) {
        _setUniformBlockAttribute(*uba.second, attrName, (void*)&attrValue, sizeof(T));
        return;
      }
    }
    CHECK(false) << "Setting standalone uniform '" << attrName << "'";
  }

  template <typename T>
  void setUniformAttribute(const std::string& attrName,
                           const std::vector<T>& attrValue,
                           const bool checkFullSize = true) {
    for (const auto& uba : _uniformBlockAttrs) {
      if (uba.second->activeAttrs.find(attrName) != uba.second->activeAttrs.end()) {
        // arrays must be expanded to minimum stride of 16
        for (uint32_t i = 0; i < attrValue.size(); i++) {
          _setUniformBlockAttribute(
              *uba.second, attrName, (void*)&attrValue[i], sizeof(T), i);
        }
        return;
      }
    }
    CHECK(false) << "Setting standalone uniform vector '" << attrName << "'";
  }

  template <typename T, size_t N>
  void setUniformAttribute(const std::string& attrName,
                           const std::array<T, N>& attrValue) {
    for (const auto& uba : _uniformBlockAttrs) {
      if (uba.second->activeAttrs.find(attrName) != uba.second->activeAttrs.end()) {
        _setUniformBlockAttribute(
            *uba.second, attrName, (void*)&attrValue[0], sizeof(T) * N);
        return;
      }
    }
    CHECK(false) << "Setting standalone uniform array '" << attrName << "'";
  }
  // note specialization for <float, 6> below

  void setSamplerAttribute(const std::string& attrName, const Texture2d* texture);
  void setSamplerAttribute(const std::string& attrName,
                           const Texture2dArray* textureArray);
  void setSamplerArrayAttribute(const std::string& attrName,
                                const std::vector<Texture2d*>& textures);
  void setSamplerArrayAttribute(const std::string& attrName,
                                const std::vector<Texture2dArray*>& textureArrays);
  void setSamplerTextureImageUnit(const std::string& attrName,
                                  const gl::GLenum startTexImageUnit);
  gl::GLenum setSamplerArrayTextureImageUnit(const std::string& attrName,
                                             const gl::GLenum startTexImageUnit,
                                             const int numElemsToSet = -1);

  // TODO(croot): support mip-maps
  void setImageLoadStoreAttribute(const std::string& attrName,
                                  const Texture2d* texture,
                                  const int layerIdx = 0);
  void setImageLoadStoreAttribute(const std::string& attrName,
                                  const Texture2dArray* textureArray,
                                  const int layerIdx = 0);
  void setImageLoadStoreAttribute(const std::string& attrName,
                                  const std::vector<Texture2d*>& textures);
  // TODO(croot): match this api with the setSamplerTextureImageUnit??
  // That function uses a gl::GLenum (i.e. GL_TEXTURE0, etc.) to create the
  // image unit. Should we do the same here?
  void setImageLoadStoreImageUnit(const std::string& attrName, const int startImgUnit);

  void setSubroutine(const std::string& subroutineAttrName,
                     const std::string& compatibleSubroutineName);
  void setSubroutines(const SubroutineMap& subroutineVals);
  void bindSubroutines();

  bool hasUniformBlock(const std::string& blockName) const;
  bool hasUniformBlockAttribute(const std::string& attrName) const;
  GLShaderBlockLayoutShPtr getUniformBlockLayout(const std::string& blockName) const;
  void bindUniformBufferToBlock(const std::string& blockName,
                                const GLUniformBufferShPtr& ubo,
                                const int idx = -1,
                                const GLShaderBlockLayoutShPtr& layoutPtr = nullptr);

  bool hasShaderStorageBlock(const std::string& blockName) const;
  bool hasShaderStorageBlockAttribute(const std::string& attrName) const;
  GLShaderBlockLayoutShPtr getShaderStorageBlockLayout(
      const std::string& blockName) const;
  void bindShaderStorageBufferToBlock(
      const std::string& blockName,
      const GLShaderStorageBufferShPtr& ssbo,
      const int idx = -1,
      const GLShaderBlockLayoutShPtr& layoutPtr = nullptr);

  bool hasVertexAttribute(const std::string& attrName) const;
  gl::GLuint getVertexAttributeLocation(const std::string& attrName) const;

  void bindLocalUniformBlocks();

 private:
  GLShader(const DeviceContext& deviceCtx);

  using AttrMap = std::unordered_map<std::string, std::unique_ptr<AttrInfo>>;
  using UniformAttrMap =
      std::unordered_map<std::string, std::unique_ptr<UniformAttrInfo>>;
  using UniformBlockAttrMap =
      std::unordered_map<std::string, std::unique_ptr<UniformBlockAttrInfo>>;
  using ShaderStorageBlockAttrMap =
      std::unordered_map<std::string, std::unique_ptr<ShaderStorageBlockAttrInfo>>;

  // map of UBO block index to binding index and UBO object
  // the latter should be unique_ptr but Resource Manager creates as shared_ptr
  using UniformBlockMap =
      std::unordered_map<gl::GLint,
                         std::pair<gl::GLint, std::shared_ptr<GLUniformBuffer>>>;

  // called from public template method only
  void _setUniformBlockAttribute(const UniformBlockAttrInfo& info,
                                 const std::string& attrName,
                                 void* attrValueBytes,
                                 uint32_t attrSize,
                                 uint32_t vectorIndex = 0);

  gl::GLuint _vertShaderId;
  gl::GLuint _geomShaderId;
  gl::GLuint _fragShaderId;
  gl::GLuint _programId;

  ShaderManager::BuilderShPtrVector _builderPtrs;

  UniformAttrMap _uniformAttrs;
  UniformBlockAttrMap _uniformBlockAttrs;
  UniformBlockMap _uniformBlocks;
  UniformSubroutineAttrMap _uniformSubroutineAttrs;
  ShaderStorageBlockAttrMap _shaderStorageBlockAttrs;
  AttrMap _vertexAttrs;

  // GLSL stage compilation
  std::string _getShaderSource(const gl::GLuint shaderId) const;
  CompileResult _compileShader(const gl::GLuint shaderId, const std::string& shaderSrc);
  void _initResource(const std::string& vertSrc,
                     const std::string& fragSrc,
                     const std::string& geomSrc = "");

  // Spir-V stage specialization
  CompileResult _compileShader(const gl::GLuint shaderId,
                               const spirv_t& spirv,
                               const std::string& entryPoint);
  void _initResource(const std::array<spirv_t, 3>& spirv,
                     const std::array<std::string, 3>& entryPoints);

  // Program
  CompileResult _linkProgram(const gl::GLuint programId);

  // Create / destroy GLShader
  void _initResource(ShaderManager::BuilderShPtrVector& builders);
  void _clone(GLShader& dest);
  void _cleanupResource() final;
  void _makeEmpty() final;

  // Reflection
  void _setupUniformBlocksAndAttrs(GLShaderShPtr& rsrcPtr);
  void _setupShaderStorageBlocksAndAttrs(GLShaderShPtr& rsrcPtr);
  void _setupVertexAttrs();
  void _setupSubroutines(const std::vector<gl::GLenum>& supportedStages);

  UniformAttrInfo* _validateAttr(const std::string& attrName);
  UniformSamplerAttr* _validateSamplerAttr(const std::string& attrName);
  UniformImageLoadStoreAttr* _validateImageLoadStoreAttr(const std::string& attrName);
  UniformBlockAttrInfo* _validateUniformBlockAttr(const std::string& blockName,
                                                  const GLUniformBufferShPtr& ubo,
                                                  const int idx);
  ShaderStorageBlockAttrInfo* _validateShaderStorageBlockAttr(
      const std::string& blockName,
      const GLShaderStorageBufferShPtr& ssbo,
      const int idx);
  UniformSubroutineAttrInfo* _validateSubroutineAttr(const std::string& attrName);
  std::unordered_map<gl::GLenum, std::vector<gl::GLuint>> _activeSubroutines;

  friend class ::GfxDriver::GL::GLResourceManager;
};

//
// specialization declaration of setUniformAttribute<float, 6>
//

template <>
void GLShader::setUniformAttribute<float, 6>(const std::string& attrName,
                                             const std::array<float, 6>& attrValue);

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLSHADER_H_
