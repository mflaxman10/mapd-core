#ifndef RENDERING_GL_RESOURCES_GLSHADERATTRINFO_H_
#define RENDERING_GL_RESOURCES_GLSHADERATTRINFO_H_

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

#include "Enums.h"
#include "Types.h"

#include <memory>
#include <set>
#include <string>
#include <unordered_map>

namespace GfxDriver {
namespace GL {

struct UniformAttrInfo {
  gl::GLenum type;
  gl::GLint size;
  gl::GLuint location;

  UniformAttrInfo(const gl::GLenum t, const gl::GLint s, const gl::GLuint l)
      : type(t), size(s), location(l) {}
  virtual ~UniformAttrInfo() {}
  virtual void setAttr(const void* data, const gl::GLint dataSize) = 0;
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

// simplified attr info object for SSBOs only
// @TODO(se) convert to new reflection
struct ShaderStorageBlockAttrInfo {
  std::string blockName;
  gl::GLint bufferSize;
  gl::GLint bufferBinding;
  GLShaderBlockLayoutShPtr blockLayoutPtr;

  ShaderStorageBlockAttrInfo(GLShader* shaderPtr,
                             const std::string& blockName,
                             const gl::GLint bufferSize,
                             const gl::GLint bufferBinding);

  void bindBuffer(const gl::GLuint bufferId);
  void bindBuffer(const gl::GLuint bufferId,
                  const uint64_t offsetBytes,
                  const uint64_t sizeBytes);

  void addActiveAttr(const std::string& attrName,
                     const gl::GLenum type,
                     const gl::GLint size,
                     const gl::GLuint idx);
};

std::unique_ptr<UniformAttrInfo> createUniformAttrInfoPtr(const gl::GLenum type,
                                                          const gl::GLint size,
                                                          const gl::GLuint location);

}  // namespace GL
}  // namespace GfxDriver
#endif  // RENDERING_GL_RESOURCES_GLSHADERATTRINFO_H_
