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

#ifdef HAVE_SPIRV
#include "../../../ShaderCompiler/Types.h"
#endif

namespace GfxDriver {
namespace GL {

class GLShader : public GLResource {
 public:
  ~GLShader();

  gl::GLuint getId() const final { return _programId; }

  std::string getVertexSource() const;
  std::string getGeometrySource() const;
  std::string getFragmentSource() const;

  bool hasUniformAttribute(const std::string& attrName);
  gl::GLenum getUniformAttributeGLType(const std::string& attrName);

  bool hasSubroutine(const std::string& attrName);

  // TODO(croot): this doesn't work if called like so:
  // shader.setUniformAttribute("attrName", 1+2);
  // Need to find a way to deal with this
  template <typename T>
  void setUniformAttribute(const std::string& attrName, const T attrValue) {
    UniformAttrInfo* info = _validateAttr(attrName);

    gl::GLint attrSz = info->size;
    RUNTIME_EX_ASSERT(attrSz == 1,
                      "Uniform attribute \"" + attrName +
                          "\" is not the appropriate size. It is size 1 but should be " +
                          std::to_string(attrSz) + ".");

    // TODO(croot): check type mismatch?
    info->setAttr((void*)&attrValue, 1);
  }

  template <typename T>
  void setUniformAttribute(const std::string& attrName,
                           const std::vector<T>& attrValue,
                           const bool checkFullSize = true) {
    UniformAttrInfo* info = _validateAttr(attrName);

    gl::GLuint attrSz = info->size;

    RUNTIME_EX_ASSERT((checkFullSize && attrSz == attrValue.size()) ||
                          (!checkFullSize && attrValue.size() < attrSz),
                      "Uniform attribute: " + attrName +
                          " is not the appropriate size. It is size " +
                          std::to_string(attrValue.size()) + " but should be " +
                          std::to_string(attrSz) + ".");

    // TODO(croot): check type mismatch?
    info->setAttr((void*)(&attrValue[0]), attrValue.size());
  }

  template <typename T, size_t N>
  void setUniformAttribute(const std::string& attrName,
                           const std::array<T, N>& attrValue) {
    UniformAttrInfo* info = _validateAttr(attrName);

    gl::GLuint attrSz = 0;

    auto matrixPtr = dynamic_cast<UniformMatrixAttr*>(info);
    if (matrixPtr) {
      attrSz = static_cast<gl::GLuint>(matrixPtr->numElems);
    } else {
      attrSz = info->size;
    }
    RUNTIME_EX_ASSERT(
        attrSz == N,
        "Uniform attribute: " + attrName + " is not the appropriate size. It is size " +
            std::to_string(N) + " but should be " + std::to_string(attrSz) + ".");

    // TODO(croot): check type mismatch?
    info->setAttr((void*)(&attrValue[0]), N);
  }

  void setSamplerAttribute(const std::string& attrName, const GLResourceShPtr& rsrc);
  void setSamplerArrayAttribute(const std::string& attrName,
                                const std::vector<GLTexture2dShPtr>& textures);
  void setSamplerArrayAttribute(const std::string& attrName,
                                const std::vector<GLTexture2dArrayShPtr>& textures);
  void setSamplerTextureImageUnit(const std::string& attrName,
                                  const gl::GLenum startTexImageUnit);
  gl::GLenum setSamplerArrayTextureImageUnit(const std::string& attrName,
                                             const gl::GLenum startTexImageUnit,
                                             const int numElemsToSet = -1);

  // TODO(croot): support mip-maps
  void setImageLoadStoreAttribute(const std::string& attrName,
                                  const GLResource* rsrc,
                                  const int layerIdx = 0);
  void setImageLoadStoreAttribute(const std::string& attrName,
                                  const GLResourceShPtr& rsrc,
                                  const int layerIdx = 0);
  void setImageLoadStoreAttribute(const std::string& attrName,
                                  const std::vector<GLTexture2dShPtr>& rsrcs);
  // TODO(croot): match this api with the setSamplerTextureImageUnit??
  // That function uses a gl::GLenum (i.e. GL_TEXTURE0, etc.) to create the
  // image unit. Should we do the same here?
  void setImageLoadStoreImageUnit(const std::string& attrName, const int startImgUnit);

  using SubroutineMap = std::unordered_map<std::string, std::string>;
  void setSubroutine(const std::string& subroutineAttrName,
                     const std::string& compatibleSubroutineName);
  void setSubroutines(const SubroutineMap& subroutineVals);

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

 private:
  GLShader(const DeviceContext& deviceCtx);

  using AttrMap = std::unordered_map<std::string, std::unique_ptr<AttrInfo>>;
  using UniformAttrMap =
      std::unordered_map<std::string, std::unique_ptr<UniformAttrInfo>>;
  using UniformBlockAttrMap =
      std::unordered_map<std::string, std::unique_ptr<UniformBlockAttrInfo>>;
  using UniformSubroutineAttrMap =
      std::unordered_map<std::string, std::unique_ptr<UniformSubroutineAttrInfo>>;
  using ShaderStorageBlockAttrMap =
      std::unordered_map<std::string, std::unique_ptr<ShaderStorageBlockAttrInfo>>;

  gl::GLuint _vertShaderId;
  gl::GLuint _geomShaderId;
  gl::GLuint _fragShaderId;
  gl::GLuint _programId;
  UniformAttrMap _uniformAttrs;
  UniformBlockAttrMap _uniformBlockAttrs;
  UniformSubroutineAttrMap _uniformSubroutineAttrs;
  ShaderStorageBlockAttrMap _shaderStorageBlockAttrs;
  AttrMap _vertexAttrs;

  std::string _getShaderSource(const gl::GLuint shaderId) const;
  gl::GLint _compileShader(const gl::GLuint shaderId,
                           const std::string& shaderSrc,
                           std::string& errStr);
  gl::GLint _linkProgram(const gl::GLuint programId, std::string& errStr);
  void _initResource(const std::string& vertSrc,
                     const std::string& fragSrc,
                     const std::string& geomSrc = "");
#ifdef HAVE_SPIRV
  void _compileShader(const gl::GLuint shaderId,
                      const ::GfxDriver::ShaderCompiler::Spirv& spirv);
  void _initResource(const ::GfxDriver::ShaderCompiler::Spirv& vertSpv,
                     const ::GfxDriver::ShaderCompiler::Spirv& fragSpv,
                     const ::GfxDriver::ShaderCompiler::Spirv& geomSpv);
#endif
  void _cleanupResource() final;
  void _makeEmpty() final;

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

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLSHADER_H_
