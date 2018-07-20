#ifndef RENDERING_GL_RESOURCES_GLSHADER_H_
#define RENDERING_GL_RESOURCES_GLSHADER_H_

#include "../../../RenderError.h"
#include "../Types.h"
#include "GLResource.h"
#include "Types.h"

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace Rendering {
namespace GL {
namespace Resources {

namespace detail {

struct AttrInfo {
  gl::GLenum type;
  gl::GLint size;
  gl::GLuint location;

  AttrInfo(const gl::GLenum t, const gl::GLint s, const gl::GLuint l)
      : type(t), size(s), location(l) {}
  ~AttrInfo() {}
};

struct UniformAttrInfo : AttrInfo {
  UniformAttrInfo(const gl::GLenum t, const gl::GLint s, const gl::GLuint l)
      : AttrInfo(t, s, l) {}
  virtual ~UniformAttrInfo() {}
  virtual void setAttr(const void* data, const gl::GLint dataSize) = 0;
};

struct UniformMatrixAttr : UniformAttrInfo {
  uint8_t numElems;
  bool transpose;

  UniformMatrixAttr(const gl::GLenum t,
                    const gl::GLint s,
                    const gl::GLuint l,
                    const gl::GLuint numCols,
                    const gl::GLuint numRows)
      : UniformAttrInfo(t, s, l), numElems(numCols * numRows), transpose(false) {}
};

struct UniformSamplerAttr : UniformAttrInfo {
  UniformSamplerAttr(const gl::GLenum t,
                     const gl::GLint s,
                     const gl::GLuint l,
                     const gl::GLenum target,
                     const gl::GLenum startTxImgUnit = gl::GL_ZERO);

  void setAttr(const void* data, const gl::GLint dataSize) final;
  gl::GLenum setTexImgUnit(const gl::GLenum texImgUnit, const int numElems = -1);

  gl::GLenum target;
  gl::GLenum startTexImgUnit;
};

struct UniformImageLoadStoreAttr : UniformAttrInfo {
  UniformImageLoadStoreAttr(const gl::GLenum t,
                            const gl::GLint s,
                            const gl::GLuint l,
                            const gl::GLenum format,
                            const gl::GLenum access = gl::GL_READ_ONLY,
                            const bool isMultisampled = false,
                            const gl::GLint startImgUnit = -1);

  void setAttr(const void* data, const gl::GLint attrSize) final;
  void setAttr(const void* data,
               const gl::GLint attrSize,
               const bool layered,
               const int layerIdx);
  void setImgUnit(const gl::GLint imgUnit, const gl::GLint attrSize);

  gl::GLenum format;
  gl::GLenum access;
  bool isMultisampled;
  gl::GLint startImgUnit;
};

// common base class for both UBOs and SSBOs
struct ShaderBlockAttrInfo {
  GLBufferType bufferType;
  std::string blockName;
  gl::GLint blockIndex;
  gl::GLint bufferSize;
  gl::GLint bufferBindingIndex;
  std::unordered_map<std::string, std::unique_ptr<UniformAttrInfo>> activeAttrs;
  GLShaderBlockLayoutShPtr blockLayoutPtr;

  ShaderBlockAttrInfo(
      const GLBufferType bufferType,
      const std::set<std::string>& supportedExtensions,
      const GLShaderShPtr& shaderPtr,
      const std::string& blockName,
      const gl::GLint blockIndex,
      const gl::GLint bufferSize,
      const gl::GLint bufferBindingIndex,
      const ShaderBlockLayoutType layoutType = ShaderBlockLayoutType::PACKED);

  void setBufferBinding(const gl::GLuint programId, const gl::GLint bindingIndex);
  void bindBuffer(const gl::GLuint bufferId);
  void bindBuffer(const gl::GLuint bufferId,
                  const size_t offsetBytes,
                  const size_t sizeBytes);

  void addActiveAttr(const std::string& attrName,
                     const gl::GLenum type,
                     const gl::GLint size,
                     const gl::GLuint idx);
};

// subclass for UBOs
struct UniformBlockAttrInfo : ShaderBlockAttrInfo {
  UniformBlockAttrInfo(
      const std::set<std::string>& supportedExtensions,
      const GLShaderShPtr& shaderPtr,
      const std::string& blockName,
      const gl::GLint blockIndex,
      const gl::GLint bufferSize,
      const gl::GLint bufferBindingIndex,
      const ShaderBlockLayoutType layoutType = ShaderBlockLayoutType::PACKED)
      : ShaderBlockAttrInfo(GLBufferType::UNIFORM_BUFFER,
                            supportedExtensions,
                            shaderPtr,
                            blockName,
                            blockIndex,
                            bufferSize,
                            bufferBindingIndex,
                            layoutType) {}
};

// subclass for SSBOs
struct ShaderStorageBlockAttrInfo : ShaderBlockAttrInfo {
  ShaderStorageBlockAttrInfo(
      const std::set<std::string>& supportedExtensions,
      const GLShaderShPtr& shaderPtr,
      const std::string& blockName,
      const gl::GLint blockIndex,
      const gl::GLint bufferSize,
      const gl::GLint bufferBindingIndex,
      const ShaderBlockLayoutType layoutType = ShaderBlockLayoutType::STD430)
      : ShaderBlockAttrInfo(GLBufferType::SHADER_STORAGE_BUFFER,
                            supportedExtensions,
                            shaderPtr,
                            blockName,
                            blockIndex,
                            bufferSize,
                            bufferBindingIndex,
                            layoutType) {}
};

struct UniformSubroutineAttrInfo : UniformAttrInfo {
  UniformSubroutineAttrInfo(
      const std::string& subroutineName,
      const gl::GLint sz,
      const gl::GLuint loc,
      const gl::GLint index,
      const gl::GLenum shaderStage,
      const std::unordered_map<std::string, gl::GLuint>& compatibleSubroutines);

  void setAttr(const void* data, const gl::GLint attrSize) final;
  gl::GLuint getCompatibleSubroutineIndex(const std::string& compatibleSubroutine);

  std::string subroutineName;
  gl::GLuint index;
  gl::GLenum shaderStage;

  std::unordered_map<std::string, gl::GLuint> compatibleSubroutines;
};

}  // namespace detail

class GLShader : public GLResource {
 public:
  ~GLShader();

  gl::GLuint getId() const final { return _programId; }
  gl::GLenum getTarget() const final { return gl::GL_SHADER; }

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
    detail::UniformAttrInfo* info = _validateAttr(attrName);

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
    detail::UniformAttrInfo* info = _validateAttr(attrName);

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
    detail::UniformAttrInfo* info = _validateAttr(attrName);

    gl::GLuint attrSz = 0;

    auto matrixPtr = dynamic_cast<detail::UniformMatrixAttr*>(info);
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
  GLShader(const RendererWkPtr& rendererPtr);

  using AttrMap = std::unordered_map<std::string, std::unique_ptr<detail::AttrInfo>>;
  using UniformAttrMap =
      std::unordered_map<std::string, std::unique_ptr<detail::UniformAttrInfo>>;
  using UniformBlockAttrMap =
      std::unordered_map<std::string, std::unique_ptr<detail::UniformBlockAttrInfo>>;
  using UniformSubroutineAttrMap =
      std::unordered_map<std::string, std::unique_ptr<detail::UniformSubroutineAttrInfo>>;
  using ShaderStorageBlockAttrMap =
      std::unordered_map<std::string,
                         std::unique_ptr<detail::ShaderStorageBlockAttrInfo>>;

  gl::GLuint _vertShaderId;
  gl::GLuint _geomShaderId;
  gl::GLuint _fragShaderId;
  gl::GLuint _programId;
  UniformAttrMap _uniformAttrs;
  UniformBlockAttrMap _uniformBlockAttrs;
  UniformSubroutineAttrMap _uniformSubroutineAttrs;
  ShaderStorageBlockAttrMap _shaderStorageBlockAttrs;
  AttrMap _vertexAttrs;

  void _initResource(const std::string& vertSrc,
                     const std::string& fragSrc,
                     const std::string& geomSrc = "");
  void _cleanupResource() final;
  void _makeEmpty() final;
  detail::UniformAttrInfo* _validateAttr(const std::string& attrName);
  detail::UniformSamplerAttr* _validateSamplerAttr(const std::string& attrName);
  detail::UniformImageLoadStoreAttr* _validateImageLoadStoreAttr(
      const std::string& attrName);
  detail::UniformBlockAttrInfo* _validateUniformBlockAttr(const std::string& blockName,
                                                          const GLUniformBufferShPtr& ubo,
                                                          const int idx);
  detail::ShaderStorageBlockAttrInfo* _validateShaderStorageBlockAttr(
      const std::string& blockName,
      const GLShaderStorageBufferShPtr& ssbo,
      const int idx);
  detail::UniformSubroutineAttrInfo* _validateSubroutineAttr(const std::string& attrName);
  std::unordered_map<gl::GLenum, std::vector<gl::GLuint>> _activeSubroutines;

  friend class ::Rendering::GL::GLResourceManager;
};

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_RESOURCES_GLSHADER_H_
