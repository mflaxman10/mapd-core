#ifndef GFXDRIVER_GL_RESOURCES_GLSHADER_H_
#define GFXDRIVER_GL_RESOURCES_GLSHADER_H_

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "GfxDriver/Drivers/GL/Resources/GLResource.h"
#include "GfxDriver/Drivers/GL/Resources/GLShaderAttrInfo.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/RenderError.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "GfxDriver/ShaderCompiler/ShaderRedecorator.h"
#include "GfxDriver/ShaderCompiler/ShaderReflection.h"

namespace GfxDriver {
namespace GL {

class GLShader : public Resource {
 public:
  explicit GLShader(const DeviceContext& deviceCtx);
  ~GLShader() override;

  ResourceHandle getResourceHandle() const final { return _programId; }

  bool hasUniformAttribute(const std::string& attrName);

  // TODO(croot): this doesn't work if called like so:
  // shader.setUniformAttribute("attrName", 1+2);
  // Need to find a way to deal with this
  template <typename T>
  void setUniformAttribute(const std::string& attrName, const T attrValue) {
    auto const& ai = _getUniformBlockAttrInfo(attrName);
    _setUniformBlockAttribute(ai, (void*)&attrValue, sizeof(T));
  }

  template <typename T>
  void setUniformAttribute(const std::string& attrName,
                           const std::vector<T>& attrValue,
                           const bool checkFullSize = true) {
    auto const& ai = _getUniformBlockAttrInfo(attrName);
    // arrays must be expanded to minimum stride of 16
    for (uint32_t i = 0; i < attrValue.size(); i++) {
      _setUniformBlockAttribute(ai, (void*)&attrValue[i], sizeof(T), i);
    }
  }

  template <typename T, size_t N>
  void setUniformAttribute(const std::string& attrName,
                           const std::array<T, N>& attrValue) {
    auto const& ai = _getUniformBlockAttrInfo(attrName);
    _setUniformBlockAttribute(ai, (void*)&attrValue[0], sizeof(T) * N);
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
                                  const uint32_t startTexImageUnit);
  uint32_t setSamplerArrayTextureImageUnit(const std::string& attrName,
                                           const uint32_t startTexImageUnit,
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
  void setImageLoadStoreImageUnit(const std::string& attrName,
                                  const uint32_t startImgUnit);

  // DEPRECATED
  // @TODO(se/scb) remove
  void setSubroutines(const SubroutineMap& subroutineVals) {
    CHECK(false) << "OpenGL Subroutine support has been removed!";
  }
  void bindSubroutines() {
    CHECK(false) << "OpenGL Subroutine support has been removed!";
  }

  bool hasShaderStorageBlock(const std::string& blockName) const;
  bool hasShaderStorageBlockAttribute(const std::string& attrName) const;
  GLShaderBlockLayoutShPtr getShaderStorageBlockLayout(
      const std::string& blockName) const;
  void bindShaderStorageBufferToBlock(const std::string& blockName,
                                      const GLShaderStorageBufferShPtr& ssbo);

  bool hasVertexAttribute(const std::string& attrName) const;
  uint32_t getVertexAttributeLocation(const std::string& attrName) const;

  void bindLocalUniformBlocks();

 private:
  using UniformAttrMap =
      std::unordered_map<std::string, std::unique_ptr<UniformAttrInfo>>;
  using UniformBlockAttrMap =
      std::unordered_map<std::string, std::unique_ptr<UniformBlockAttrInfo>>;
  using ShaderStorageBlockAttrMap =
      std::unordered_map<std::string, std::unique_ptr<ShaderStorageBlockAttrInfo>>;
  using CompileResult = std::pair<gl::GLint, std::string>;

  // map of UBO binding to UBO object
  // the latter should be unique_ptr but UniformBuffer is not yet a "new" resource
  using UniformBlockMap = std::unordered_map<gl::GLint, std::shared_ptr<GLUniformBuffer>>;

  // called from public template method only
  const ShaderReflection::BufferAttrInfo& _getUniformBlockAttrInfo(
      const std::string& attrName) const;
  void _setUniformBlockAttribute(const ShaderReflection::BufferAttrInfo& ai,
                                 void* attrValueBytes,
                                 uint32_t attrSize,
                                 uint32_t vectorIndex = 0);

  gl::GLuint _vertShaderId;
  gl::GLuint _geomShaderId;
  gl::GLuint _fragShaderId;
  gl::GLuint _programId;

  ShaderManager::BuilderShPtrVector _builderPtrs;

  UniformAttrMap _uniformAttrs;
  UniformBlockMap _uniformBlocks;
  ShaderStorageBlockAttrMap _shaderStorageBlockAttrs;
  ShaderRedecorator shader_redecorator_;

  // Create / destroy GLShader
  CompileResult _compileShader(ShaderManager::Builder& builder);
  CompileResult _linkProgram(const gl::GLuint programId);
  void _initResource(const std::string& resourceTrackingString,
                     ShaderManager::BuilderShPtrVector& builders);
  void _clone(GLShader& dest);
  void _cleanupResource() final;
  void _makeEmpty() final;

  // Reflection
  void _setupUniformBlocksAndAttrs(GLShaderShPtr& rsrcPtr);
  void _setupShaderStorageBlocksAndAttrs(GLShaderShPtr& rsrcPtr);

  UniformAttrInfo* _validateAttr(const std::string& attrName);
  UniformSamplerAttr* _validateSamplerAttr(const std::string& attrName);
  UniformImageLoadStoreAttr* _validateImageLoadStoreAttr(const std::string& attrName);
  ShaderStorageBlockAttrInfo* _validateShaderStorageBlockAttr(
      const std::string& blockName,
      const GLShaderStorageBufferShPtr& ssbo);

  friend class ::GfxDriver::GL::GLResourceManager;
};  // namespace GL

//
// specialization declaration of setUniformAttribute<float, 6>
//

template <>
void GLShader::setUniformAttribute<float, 6>(const std::string& attrName,
                                             const std::array<float, 6>& attrValue);

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLSHADER_H_
