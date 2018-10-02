#ifndef RENDERING_GL_RESOURCES_GLSHADERATTRINFO_H_
#define RENDERING_GL_RESOURCES_GLSHADERATTRINFO_H_

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

#include "Enums.h"
#include "Types.h"

#include <memory>
#include <string>
#include <unordered_map>

namespace GfxDriver {
namespace GL {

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
      const GLShaderShPtr& shaderPtr,
      const std::string& blockName,
      const gl::GLint blockIndex,
      const gl::GLint bufferSize,
      const gl::GLint bufferBindingIndex,
      const ShaderBlockLayoutType layoutType = ShaderBlockLayoutType::PACKED);

  void setBufferBinding(const gl::GLuint programId, const gl::GLint bindingIndex);
  void bindBuffer(const gl::GLuint bufferId);
  void bindBuffer(const gl::GLuint bufferId,
                  const uint64_t offsetBytes,
                  const uint64_t sizeBytes);

  void addActiveAttr(const std::string& attrName,
                     const gl::GLenum type,
                     const gl::GLint size,
                     const gl::GLuint idx,
                     const bool useInt64);
};

// subclass for UBOs
struct UniformBlockAttrInfo : ShaderBlockAttrInfo {
  UniformBlockAttrInfo(
      const GLShaderShPtr& shaderPtr,
      const std::string& blockName,
      const gl::GLint blockIndex,
      const gl::GLint bufferSize,
      const gl::GLint bufferBindingIndex,
      const ShaderBlockLayoutType layoutType = ShaderBlockLayoutType::PACKED)
      : ShaderBlockAttrInfo(GLBufferType::UNIFORM_BUFFER,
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
      const GLShaderShPtr& shaderPtr,
      const std::string& blockName,
      const gl::GLint blockIndex,
      const gl::GLint bufferSize,
      const gl::GLint bufferBindingIndex,
      const ShaderBlockLayoutType layoutType = ShaderBlockLayoutType::STD430)
      : ShaderBlockAttrInfo(GLBufferType::SHADER_STORAGE_BUFFER,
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

std::unique_ptr<UniformAttrInfo> createUniformAttrInfoPtr(const gl::GLenum type,
                                                          const gl::GLint size,
                                                          const gl::GLuint location,
                                                          bool useInt64);

}  // namespace GL
}  // namespace GfxDriver
#endif  // RENDERING_GL_RESOURCES_GLSHADERATTRINFO_H_